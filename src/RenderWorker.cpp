#include "RenderWorker.h"

#include <QList>

namespace fr {

void RenderWorker::supersede(std::uint64_t newestJob)
{
    m_newestJob.store(newestJob);
    m_cancel.store(true);
}

void RenderWorker::shutdown()
{
    m_abort.store(true);
    m_cancel.store(true);
}

void RenderWorker::setDevicePixelRatio(double dpr)
{
    m_dpr.store(dpr);
}

RenderResult RenderWorker::renderStamped(const FractalParams &p, Backend backend, const std::atomic<bool> &cancel)
{
    RenderResult r = m_renderer.render(p, backend, cancel);
    // Stamped here, while this is the only reference to the pixels: setting
    // it on a shared QImage later would copy the whole frame.
    r.image.setDevicePixelRatio(m_dpr.load());
    return r;
}

void RenderWorker::render(FractalParams p, Backend backend, bool preview, std::uint64_t job)
{
    // A newer request may already be waiting; then don't bother rendering
    // (supersede() can also raise the flag mid-render).
    m_cancel.store(m_newestJob.load() != job || m_abort.load());
    emit renderDone(renderStamped(p, backend, m_cancel), preview, job);
}

void RenderWorker::benchmark(FractalParams p, int repeats)
{
    QList<Backend> backends{Backend::CpuSingle, Backend::CpuMulti};
    if (FractalRenderer::cudaSupported()) backends << Backend::Cuda;

    double reference = 0.0; // best single-threaded time, the speedup base
    RenderResult last;
    for (Backend b : backends) {
        RenderResult best;
        for (int i = 0; i < repeats && !m_abort.load(); ++i) {
            RenderResult r = renderStamped(p, b, m_abort);
            if (r.ok && (!best.ok || r.milliseconds < best.milliseconds)) best = r;
        }
        if (!best.ok) {
            emit benchmarkLine(QStringLiteral("%1: <i>failed</i>").arg(FractalRenderer::backendName(b)));
            continue;
        }
        if (b == Backend::CpuSingle) reference = best.milliseconds;
        const double speedup = (reference > 0.0 && best.milliseconds > 0.0) ? reference / best.milliseconds : 1.0;
        emit benchmarkLine(QStringLiteral("%1: <b>%2 ms</b> (%3×)")
                               .arg(best.backendName)
                               .arg(best.milliseconds, 0, 'f', 2)
                               .arg(speedup, 0, 'f', 1));
        last = best;
    }
    emit benchmarkDone(last);
}

void RenderWorker::exportPng(FractalParams p, Backend backend, QString path)
{
    const RenderResult r = m_renderer.render(p, backend, m_abort);
    const bool ok = r.ok && r.image.save(path, "PNG");
    emit exportDone(ok, path, r.milliseconds);
}

} // namespace fr
