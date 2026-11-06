// Lives on a dedicated QThread and owns the only FractalRenderer, so heavy
// CPU renders never block the GUI. MainWindow talks to it through queued
// signal/slot connections and keeps at most one job in flight.
#pragma once

#include "FractalRenderer.h"
#include "Types.h"

#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>

namespace fr {

class RenderWorker : public QObject {
    Q_OBJECT
public:
    // Thread-safe. Marks `newestJob` as the request that matters: a running
    // interactive render with a different id gives up at the next row.
    void supersede(std::uint64_t newestJob);

    // Thread-safe. Aborts whatever is running so the thread can quit.
    void shutdown();

    // Thread-safe. Scale factor stamped on produced images, so the canvas
    // can show them 1:1 on a high-DPI screen without copying them.
    void setDevicePixelRatio(double dpr);

public slots:
    // Interactive render; `preview` and `job` are echoed back in renderDone.
    void render(fr::FractalParams p, fr::Backend backend, bool preview, std::uint64_t job);

    // Renders with every back-end `repeats` times and reports the best time
    // per back-end, one line at a time so the UI updates progressively.
    void benchmark(fr::FractalParams p, int repeats);

    // Renders `p` (already scaled to the export size) and saves a PNG.
    void exportPng(fr::FractalParams p, fr::Backend backend, QString path);

signals:
    void renderDone(fr::RenderResult result, bool preview, std::uint64_t job);
    void benchmarkLine(QString richText);
    void benchmarkDone(fr::RenderResult lastResult);
    void exportDone(bool ok, QString path, double milliseconds);

private:
    FractalRenderer m_renderer;
    std::atomic<std::uint64_t> m_newestJob{0};
    std::atomic<bool> m_cancel{false}; // interactive renders
    std::atomic<bool> m_abort{false};  // everything, at shutdown
    std::atomic<double> m_dpr{1.0};

    RenderResult renderStamped(const FractalParams &p, Backend backend, const std::atomic<bool> &cancel);
};

} // namespace fr
