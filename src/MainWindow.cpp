#include "MainWindow.h"

#include "FractalWidget.h"
#include "RenderWorker.h"

#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace fr {

namespace {

constexpr int kBenchmarkRepeats = 3;
constexpr int kPanelWidth = 300;
constexpr int kStatusMessageMs = 6000;

QString ms(double value, int decimals = 2)
{
    return QString::number(value, 'f', decimals);
}

} // namespace

MainWindow::MainWindow()
{
    setWindowTitle(QStringLiteral("Fractal Studio — CPU vs CUDA"));

    m_canvas = new FractalWidget;

    auto *central = new QWidget;
    auto *layout = new QHBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(buildPanel());
    layout->addWidget(m_canvas, 1);
    setCentralWidget(central);
    resize(1200, 760);

    m_coordLabel = new QLabel(QStringLiteral("c = —"));
    m_zoomLabel = new QLabel;
    statusBar()->addWidget(m_coordLabel, 1);
    statusBar()->addPermanentWidget(m_zoomLabel);
    updateZoomLabel();

    startWorker();
    connectControls();
    // The canvas' first resize (on show) triggers the initial render.
}

MainWindow::~MainWindow()
{
    m_worker->shutdown(); // abandons a long CPU render instead of waiting for it
    m_thread.quit();
    m_thread.wait();
}

// ---- setup ------------------------------------------------------------------

QWidget *MainWindow::buildPanel()
{
    // fractal
    m_typeCombo = new QComboBox;
    for (int i = 0; i < static_cast<int>(std::size(kFractalNames)); ++i)
        m_typeCombo->addItem(QString::fromUtf8(kFractalNames[i]), i);

    m_powerSpin = new QSpinBox;
    m_powerSpin->setRange(3, 8);
    m_powerSpin->setValue(m_params.power);
    m_powerSpin->setToolTip(QStringLiteral("Exponent n of zⁿ + c (Multibrot only)"));
    m_powerSpin->setEnabled(false);

    const auto juliaSpin = [](double value) {
        auto *spin = new QDoubleSpinBox;
        spin->setRange(-2.0, 2.0);
        spin->setSingleStep(0.01);
        spin->setDecimals(4);
        spin->setValue(value);
        spin->setEnabled(false);
        return spin;
    };
    m_juliaRe = juliaSpin(m_params.juliaCX);
    m_juliaIm = juliaSpin(m_params.juliaCY);

    auto *fractalForm = new QFormLayout;
    fractalForm->addRow(QStringLiteral("Fractal"), m_typeCombo);
    fractalForm->addRow(QStringLiteral("Power n"), m_powerSpin);
    fractalForm->addRow(QStringLiteral("Julia cRe"), m_juliaRe);
    fractalForm->addRow(QStringLiteral("Julia cIm"), m_juliaIm);
    auto *fractalBox = new QGroupBox(QStringLiteral("Fractal"));
    fractalBox->setLayout(fractalForm);

    // rendering
    m_iterSpin = new QSpinBox;
    m_iterSpin->setRange(10, 20000);
    m_iterSpin->setSingleStep(50);
    m_iterSpin->setValue(m_params.maxIter);

    m_precisionCombo = new QComboBox;
    m_precisionCombo->addItems({QStringLiteral("float (fast)"), QStringLiteral("double (deep zoom)")});
    m_precisionCombo->setToolTip(QStringLiteral("float bottoms out around span 1e-5;\n"
                                                "double reaches ~1e-13 but is heavily\n"
                                                "throttled on consumer GPUs (FP64 ≈ 1:64)"));

    m_aaCombo = new QComboBox;
    m_aaCombo->addItems({QStringLiteral("Off"), QStringLiteral("2×2")});
    m_aaCombo->setToolTip(QStringLiteral("Ordered supersampling: renders at 2× resolution\n"
                                         "and box-filters down (4× the work)"));

    m_backendCombo = new QComboBox;
    for (Backend b : {Backend::CpuSingle, Backend::CpuMulti})
        m_backendCombo->addItem(FractalRenderer::backendName(b), static_cast<int>(b));
    if (FractalRenderer::cudaSupported()) {
        m_backendCombo->addItem(FractalRenderer::backendName(Backend::Cuda), static_cast<int>(Backend::Cuda));
        m_backendCombo->setCurrentIndex(m_backendCombo->count() - 1); // prefer the GPU
    }

    auto *renderForm = new QFormLayout;
    renderForm->addRow(QStringLiteral("Max iter"), m_iterSpin);
    renderForm->addRow(QStringLiteral("Precision"), m_precisionCombo);
    renderForm->addRow(QStringLiteral("Antialiasing"), m_aaCombo);
    renderForm->addRow(QStringLiteral("Backend"), m_backendCombo);
    auto *renderBox = new QGroupBox(QStringLiteral("Rendering"));
    renderBox->setLayout(renderForm);

    // color
    m_paletteCombo = new QComboBox;
    for (const char *name : kPaletteNames) m_paletteCombo->addItem(QString::fromUtf8(name));

    m_densitySlider = new QSlider(Qt::Horizontal);
    m_densitySlider->setRange(25, 400); // 0.25 .. 4.0
    m_densitySlider->setValue(100);
    m_densitySlider->setToolTip(QStringLiteral("Stretches / compresses the palette cycle"));

    m_offsetSlider = new QSlider(Qt::Horizontal);
    m_offsetSlider->setRange(0, 99); // 0.00 .. 0.99
    m_offsetSlider->setToolTip(QStringLiteral("Rotates the palette"));

    auto *colorForm = new QFormLayout;
    colorForm->addRow(QStringLiteral("Palette"), m_paletteCombo);
    colorForm->addRow(QStringLiteral("Density"), m_densitySlider);
    colorForm->addRow(QStringLiteral("Offset"), m_offsetSlider);
    auto *colorBox = new QGroupBox(QStringLiteral("Color"));
    colorBox->setLayout(colorForm);

    // actions
    m_benchButton = new QPushButton(QStringLiteral("Benchmark all backends"));
    m_benchButton->setToolTip(QStringLiteral("%1 runs per back-end, best time reported (Ctrl+B)").arg(kBenchmarkRepeats));
    auto *resetButton = new QPushButton(QStringLiteral("Reset view"));
    resetButton->setToolTip(QStringLiteral("Ctrl+R"));

    m_exportButton = new QPushButton(QStringLiteral("Export PNG…"));
    m_exportButton->setToolTip(QStringLiteral("Renders at the chosen multiple of the current\n"
                                              "view size with 2×2 supersampling (Ctrl+E)"));
    m_exportScale = new QComboBox;
    for (int scale : {1, 2, 4}) m_exportScale->addItem(QStringLiteral("%1×").arg(scale), scale);
    m_exportScale->setCurrentIndex(1);
    auto *exportRow = new QHBoxLayout;
    exportRow->addWidget(m_exportButton, 1);
    exportRow->addWidget(m_exportScale);

    // timing
    m_timingLabel = new QLabel(QStringLiteral("—"));
    m_timingLabel->setWordWrap(true);
    m_benchLabel = new QLabel;
    m_benchLabel->setWordWrap(true);
    m_benchLabel->setTextFormat(Qt::RichText);
    auto *separator = new QFrame;
    separator->setFrameShape(QFrame::HLine);

    auto *timingLayout = new QVBoxLayout;
    timingLayout->addWidget(m_timingLabel);
    timingLayout->addWidget(separator);
    timingLayout->addWidget(m_benchLabel);
    auto *timingBox = new QGroupBox(QStringLiteral("Timing"));
    timingBox->setLayout(timingLayout);

    auto *hint = new QLabel(QStringLiteral("Scroll to zoom · drag to pan\n"
                                           "Right-click: pick Julia c at cursor"));
    hint->setStyleSheet(QStringLiteral("color: #888;"));

    auto *panelLayout = new QVBoxLayout;
    panelLayout->addWidget(fractalBox);
    panelLayout->addWidget(renderBox);
    panelLayout->addWidget(colorBox);
    panelLayout->addWidget(m_benchButton);
    panelLayout->addWidget(resetButton);
    panelLayout->addLayout(exportRow);
    panelLayout->addWidget(timingBox);
    panelLayout->addStretch();
    panelLayout->addWidget(hint);

    auto *panel = new QWidget;
    panel->setLayout(panelLayout);
    panel->setFixedWidth(kPanelWidth);

    connect(resetButton, &QPushButton::clicked, this, [this] {
        resetView();
        requestRender(false);
    });
    new QShortcut(QKeySequence(QStringLiteral("Ctrl+R")), this, resetButton, &QPushButton::click);
    return panel;
}

void MainWindow::startWorker()
{
    m_worker = new RenderWorker;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(this, &MainWindow::renderJob, m_worker, &RenderWorker::render, Qt::QueuedConnection);
    connect(this, &MainWindow::benchmarkJob, m_worker, &RenderWorker::benchmark, Qt::QueuedConnection);
    connect(this, &MainWindow::exportJob, m_worker, &RenderWorker::exportPng, Qt::QueuedConnection);

    connect(m_worker, &RenderWorker::renderDone, this, &MainWindow::onRenderDone, Qt::QueuedConnection);
    connect(m_worker, &RenderWorker::benchmarkLine, this, &MainWindow::onBenchmarkLine, Qt::QueuedConnection);
    connect(m_worker, &RenderWorker::benchmarkDone, this, &MainWindow::onBenchmarkDone, Qt::QueuedConnection);
    connect(m_worker, &RenderWorker::exportDone, this, &MainWindow::onExportDone, Qt::QueuedConnection);

    m_thread.start();
}

void MainWindow::connectControls()
{
    connect(m_typeCombo, &QComboBox::currentIndexChanged, this, &MainWindow::onTypeChanged);
    for (QSpinBox *spin : {m_powerSpin, m_iterSpin})
        connect(spin, &QSpinBox::valueChanged, this, &MainWindow::onControlsChanged);
    for (QDoubleSpinBox *spin : {m_juliaRe, m_juliaIm})
        connect(spin, &QDoubleSpinBox::valueChanged, this, &MainWindow::onControlsChanged);
    for (QComboBox *combo : {m_precisionCombo, m_aaCombo, m_backendCombo, m_paletteCombo})
        connect(combo, &QComboBox::currentIndexChanged, this, &MainWindow::onControlsChanged);
    for (QSlider *slider : {m_densitySlider, m_offsetSlider})
        connect(slider, &QSlider::valueChanged, this, &MainWindow::onControlsChanged);

    connect(m_benchButton, &QPushButton::clicked, this, &MainWindow::onBenchmark);
    connect(m_exportButton, &QPushButton::clicked, this, &MainWindow::onExport);
    new QShortcut(QKeySequence(QStringLiteral("Ctrl+B")), this, this, &MainWindow::onBenchmark);
    new QShortcut(QKeySequence(QStringLiteral("Ctrl+E")), this, this, &MainWindow::onExport);

    connect(m_canvas, &FractalWidget::zoomRequested, this, &MainWindow::onZoom);
    connect(m_canvas, &FractalWidget::panRequested, this, &MainWindow::onPan);
    connect(m_canvas, &FractalWidget::canvasResized, this, &MainWindow::onCanvasResized);
    connect(m_canvas, &FractalWidget::hovered, this, &MainWindow::onHovered);
    connect(m_canvas, &FractalWidget::juliaSeedPicked, this, &MainWindow::onJuliaSeedPicked);
}

// ---- view ---------------------------------------------------------------------

Backend MainWindow::currentBackend() const
{
    return static_cast<Backend>(m_backendCombo->currentData().toInt());
}

QPointF MainWindow::toComplex(QPointF devicePos) const
{
    const double scale = m_params.spanX / m_params.width;
    return {m_params.centerX + (devicePos.x() - m_params.width * 0.5) * scale,
            m_params.centerY + (devicePos.y() - m_params.height * 0.5) * scale};
}

void MainWindow::readControls()
{
    m_params.type = static_cast<FractalType>(m_typeCombo->currentData().toInt());
    m_params.power = m_powerSpin->value();
    m_params.juliaCX = m_juliaRe->value();
    m_params.juliaCY = m_juliaIm->value();
    m_params.maxIter = m_iterSpin->value();
    m_params.doublePrecision = m_precisionCombo->currentIndex() == 1;
    m_params.supersample = m_aaCombo->currentIndex() == 1 ? 2 : 1;
    m_params.palette = m_paletteCombo->currentIndex();
    m_params.colorDensity = static_cast<float>(m_densitySlider->value()) / 100.0f;
    m_params.colorOffset = static_cast<float>(m_offsetSlider->value()) / 100.0f;
}

void MainWindow::resetView()
{
    switch (m_params.type) {
    case FractalType::Julia:
        m_params.centerX = 0.0;
        m_params.centerY = 0.0;
        break;
    case FractalType::BurningShip: // frames the whole ship, antennas up
        m_params.centerX = -0.4;
        m_params.centerY = -0.4;
        break;
    default:
        m_params.centerX = -0.5;
        m_params.centerY = 0.0;
        break;
    }
    m_params.spanX = defaultSpan(m_params.type);
    updateZoomLabel();
}

void MainWindow::updateZoomLabel()
{
    const double zoom = defaultSpan(m_params.type) / m_params.spanX;
    m_zoomLabel->setText(QStringLiteral("zoom %1×").arg(zoom < 1000.0 ? QString::number(zoom, 'f', 1) : QString::number(zoom, 'g', 3)));
}

// ---- jobs -----------------------------------------------------------------------
//
// At most one job runs on the worker. While one runs, the newest render
// request replaces the previous pending one, and the running render is told
// to give up (latest-wins). A benchmark or export asked for meanwhile runs
// once the worker is free. After a preview lands with nothing newer queued,
// the full-quality frame follows automatically.

void MainWindow::requestRender(bool preview)
{
    if (m_params.width <= 0 || m_params.height <= 0) return;

    PendingRender r{m_params, currentBackend(), preview, ++m_jobCounter};
    if (r.backend == Backend::Cuda) r.preview = false; // a full GPU frame is quick enough
    if (r.preview) {
        // Quick half-resolution frame; the canvas stretches it meanwhile.
        r.params.width = std::max(1, r.params.width / 2);
        r.params.height = std::max(1, r.params.height / 2);
        r.params.supersample = 1;
    }
    m_viewSharp = false;
    m_worker->supersede(r.job);
    if (m_activity == Activity::Idle)
        dispatch(r);
    else
        m_pending = r;
}

void MainWindow::dispatch(const PendingRender &r)
{
    setActivity(Activity::Render);
    emit renderJob(r.params, r.backend, r.preview, r.job);
}

void MainWindow::startBenchmark()
{
    m_benchLines.clear();
    m_benchLines << QStringLiteral("<b>Benchmark</b> (%1×%2, %3 iter, %4%5)")
                        .arg(m_params.width)
                        .arg(m_params.height)
                        .arg(m_params.maxIter)
                        .arg(m_params.doublePrecision ? QStringLiteral("double") : QStringLiteral("float"))
                        .arg(m_params.supersample > 1 ? QStringLiteral(", 2×2 AA") : QString());
    onBenchmarkLine(QString());
    setActivity(Activity::Benchmark);
    emit benchmarkJob(m_params, kBenchmarkRepeats);
}

void MainWindow::startExport(const FractalParams &p, const QString &path)
{
    statusBar()->showMessage(QStringLiteral("Exporting %1×%2…").arg(p.width).arg(p.height));
    setActivity(Activity::Export);
    emit exportJob(p, currentBackend(), path);
}

void MainWindow::setActivity(Activity a)
{
    m_activity = a;
    const bool free = a == Activity::Idle || a == Activity::Render;
    m_benchButton->setEnabled(free);
    m_exportButton->setEnabled(free);
}

void MainWindow::onIdle()
{
    setActivity(Activity::Idle);
    if (m_pending) {
        const PendingRender r = *m_pending;
        m_pending.reset();
        dispatch(r);
    } else if (m_deferred) {
        const auto action = std::exchange(m_deferred, nullptr);
        action();
    } else if (!m_viewSharp) {
        requestRender(false); // settle to a sharp full-resolution frame
    }
}

// ---- slots ----------------------------------------------------------------------

void MainWindow::onControlsChanged()
{
    readControls();
    requestRender(false);
}

void MainWindow::onTypeChanged()
{
    readControls();
    m_juliaRe->setEnabled(m_params.type == FractalType::Julia);
    m_juliaIm->setEnabled(m_params.type == FractalType::Julia);
    m_powerSpin->setEnabled(m_params.type == FractalType::Multibrot);
    resetView();
    requestRender(false);
}

void MainWindow::onBenchmark()
{
    if (m_activity == Activity::Benchmark || m_activity == Activity::Export) return;
    readControls();
    if (m_activity == Activity::Idle)
        startBenchmark();
    else
        m_deferred = [this] { startBenchmark(); };
}

void MainWindow::onExport()
{
    if (m_activity == Activity::Benchmark || m_activity == Activity::Export) return;
    readControls();

    const QString suggested = QStringLiteral("fractal_%1.png").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_hhmmss")));
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export PNG"), suggested, QStringLiteral("PNG images (*.png)"));
    if (path.isEmpty()) return;

    const int scale = m_exportScale->currentData().toInt();
    FractalParams p = m_params;
    p.width *= scale;
    p.height *= scale;
    p.supersample = 2; // exports always get antialiasing

    if (m_activity == Activity::Idle)
        startExport(p, path);
    else
        m_deferred = [this, p, path] { startExport(p, path); };
}

void MainWindow::onZoom(QPointF pos, double factor)
{
    // Keep the complex point under the cursor fixed while the span changes.
    const QPointF anchor = toComplex(pos);
    m_params.spanX *= factor;
    const double scale = m_params.spanX / m_params.width;
    m_params.centerX = anchor.x() - (pos.x() - m_params.width * 0.5) * scale;
    m_params.centerY = anchor.y() - (pos.y() - m_params.height * 0.5) * scale;
    updateZoomLabel();
    requestRender(true);
}

void MainWindow::onPan(QPointF delta)
{
    const double scale = m_params.spanX / m_params.width;
    m_params.centerX -= delta.x() * scale;
    m_params.centerY -= delta.y() * scale;
    requestRender(true);
}

void MainWindow::onCanvasResized(QSize size)
{
    m_params.width = size.width();
    m_params.height = size.height();
    m_worker->setDevicePixelRatio(m_canvas->devicePixelRatio());
    requestRender(true);
}

void MainWindow::onHovered(QPointF pos)
{
    const QPointF c = toComplex(pos);
    m_coordLabel->setText(QStringLiteral("c = %1 %2 %3i · span %4")
                              .arg(c.x(), 0, 'f', 10)
                              .arg(c.y() < 0 ? QStringLiteral("−") : QStringLiteral("+"))
                              .arg(std::abs(c.y()), 0, 'f', 10)
                              .arg(m_params.spanX, 0, 'g', 3));
}

void MainWindow::onJuliaSeedPicked(QPointF pos)
{
    if (m_params.type == FractalType::Julia) return; // the seed comes from another set
    const QPointF c = toComplex(pos);
    {
        const QSignalBlocker b1(m_juliaRe), b2(m_juliaIm), b3(m_typeCombo);
        m_juliaRe->setValue(std::clamp(c.x(), -2.0, 2.0));
        m_juliaIm->setValue(std::clamp(c.y(), -2.0, 2.0));
        m_typeCombo->setCurrentIndex(m_typeCombo->findData(static_cast<int>(FractalType::Julia)));
    }
    onTypeChanged(); // enables the spins, resets the view, renders
}

void MainWindow::onRenderDone(const RenderResult &r, bool preview, std::uint64_t job)
{
    // Show the frame only if nothing newer is waiting: a stale frame would
    // flash the old view before the pending render replaces it.
    const bool current = job == m_jobCounter;
    if (r.ok && current) {
        m_canvas->setImage(r.image);
        if (!preview) {
            m_viewSharp = true;
            m_timingLabel->setText(QStringLiteral("%1\n%2 ms").arg(r.backendName, ms(r.milliseconds)));
        }
    } else if (!r.ok && !r.cancelled) {
        m_timingLabel->setText(QStringLiteral("%1\nfailed: %2").arg(r.backendName, r.error));
        m_viewSharp = true; // nothing to settle to
    }
    onIdle();
}

void MainWindow::onBenchmarkLine(const QString &line)
{
    if (!line.isEmpty()) m_benchLines << line;
    m_benchLabel->setText(m_benchLines.join(QStringLiteral("<br/>")) + QStringLiteral("<br/><i>running…</i>"));
}

void MainWindow::onBenchmarkDone(const RenderResult &last)
{
    m_benchLabel->setText(m_benchLines.join(QStringLiteral("<br/>")));
    if (last.ok && !m_pending) {
        m_canvas->setImage(last.image); // leave the last (fastest back-end's) frame on screen
        m_viewSharp = true;
    }
    onIdle();
}

void MainWindow::onExportDone(bool ok, const QString &path, double milliseconds)
{
    statusBar()->showMessage(ok ? QStringLiteral("Saved %1 (%2 ms)").arg(path, ms(milliseconds, 0))
                                : QStringLiteral("Export failed: %1").arg(path),
                             kStatusMessageMs);
    onIdle();
}

} // namespace fr
