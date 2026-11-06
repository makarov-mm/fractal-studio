// Parameter panel, canvas, status bar and the single-job-in-flight protocol
// with the render thread.
#pragma once

#include "FractalRenderer.h"
#include "Types.h"

#include <QMainWindow>
#include <QStringList>
#include <QThread>

#include <cstdint>
#include <functional>
#include <optional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;

namespace fr {

class FractalWidget;
class RenderWorker;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;

signals:
    // Jobs posted to the worker thread.
    void renderJob(fr::FractalParams p, fr::Backend backend, bool preview, std::uint64_t job);
    void benchmarkJob(fr::FractalParams p, int repeats);
    void exportJob(fr::FractalParams p, fr::Backend backend, QString path);

private:
    enum class Activity { Idle, Render, Benchmark, Export };

    struct PendingRender {
        FractalParams params;
        Backend backend;
        bool preview;
        std::uint64_t job;
    };

    // setup
    QWidget *buildPanel();
    void startWorker();
    void connectControls();

    // view
    [[nodiscard]] Backend currentBackend() const;
    [[nodiscard]] QPointF toComplex(QPointF devicePos) const;
    void readControls();
    void resetView();
    void updateZoomLabel();

    // jobs
    void requestRender(bool preview);
    void dispatch(const PendingRender &r);
    void startBenchmark();
    void startExport(const FractalParams &p, const QString &path);
    void setActivity(Activity a);
    void onIdle();

    // slots
    void onControlsChanged();
    void onTypeChanged();
    void onBenchmark();
    void onExport();
    void onZoom(QPointF devicePos, double factor);
    void onPan(QPointF deviceDelta);
    void onCanvasResized(QSize deviceSize);
    void onHovered(QPointF devicePos);
    void onJuliaSeedPicked(QPointF devicePos);
    void onRenderDone(const RenderResult &result, bool preview, std::uint64_t job);
    void onBenchmarkLine(const QString &line);
    void onBenchmarkDone(const RenderResult &last);
    void onExportDone(bool ok, const QString &path, double milliseconds);

    FractalParams m_params;

    // worker thread
    QThread m_thread;
    RenderWorker *m_worker = nullptr;
    Activity m_activity = Activity::Idle;
    std::uint64_t m_jobCounter = 0;         // id of the newest render request
    std::optional<PendingRender> m_pending; // newest request made while busy
    std::function<void()> m_deferred;       // benchmark / export asked for while busy
    bool m_viewSharp = false;               // the canvas shows a full-resolution frame

    // widgets
    FractalWidget *m_canvas = nullptr;
    QComboBox *m_typeCombo = nullptr;
    QSpinBox *m_powerSpin = nullptr;
    QDoubleSpinBox *m_juliaRe = nullptr;
    QDoubleSpinBox *m_juliaIm = nullptr;
    QSpinBox *m_iterSpin = nullptr;
    QComboBox *m_precisionCombo = nullptr;
    QComboBox *m_aaCombo = nullptr;
    QComboBox *m_backendCombo = nullptr;
    QComboBox *m_paletteCombo = nullptr;
    QSlider *m_densitySlider = nullptr;
    QSlider *m_offsetSlider = nullptr;
    QPushButton *m_benchButton = nullptr;
    QPushButton *m_exportButton = nullptr;
    QComboBox *m_exportScale = nullptr;
    QLabel *m_timingLabel = nullptr;
    QLabel *m_benchLabel = nullptr;
    QLabel *m_coordLabel = nullptr;
    QLabel *m_zoomLabel = nullptr;
    QStringList m_benchLines;
};

} // namespace fr
