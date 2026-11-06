#include "FractalRenderer.h"

#include "FractalMath.h"

#ifdef HAVE_CUDA
#include "CudaFractal.h"
#endif

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <thread>

namespace fr {

namespace {

template <typename T, FractalType Type>
void renderRow(const FractalParams &p, const Grid &g, std::uint32_t *row, int py)
{
    for (int px = 0; px < g.width; ++px) row[px] = renderPixel<T, Type>(p, g, px, py);
}

using RowFn = void (*)(const FractalParams &, const Grid &, std::uint32_t *, int);

template <typename T>
RowFn rowFunction(FractalType type)
{
    switch (type) {
    case FractalType::Julia:       return &renderRow<T, FractalType::Julia>;
    case FractalType::BurningShip: return &renderRow<T, FractalType::BurningShip>;
    case FractalType::Tricorn:     return &renderRow<T, FractalType::Tricorn>;
    case FractalType::Multibrot:   return &renderRow<T, FractalType::Multibrot>;
    default:                       return &renderRow<T, FractalType::Mandelbrot>;
    }
}

RowFn rowFunction(const FractalParams &p)
{
    return p.doublePrecision ? rowFunction<double>(p.type) : rowFunction<float>(p.type);
}

// Renders every row of the grid into `target` with `threads` workers. Rows
// are handed out one at a time, so the expensive rows (near the set) spread
// evenly over the workers. Returns false if cancelled midway.
bool renderRows(const FractalParams &p, const Grid &g, std::uint32_t *target, int threads,
                const std::atomic<bool> &cancel)
{
    const RowFn row = rowFunction(p);
    std::atomic<int> nextRow{0};
    const auto work = [&] {
        for (int py = nextRow.fetch_add(1, std::memory_order_relaxed); py < g.height;
             py = nextRow.fetch_add(1, std::memory_order_relaxed)) {
            if (cancel.load(std::memory_order_relaxed)) return;
            row(p, g, target + static_cast<std::size_t>(py) * g.width, py);
        }
    };
    std::vector<std::thread> pool;
    pool.reserve(static_cast<std::size_t>(std::max(0, threads - 1)));
    for (int i = 1; i < threads; ++i) pool.emplace_back(work);
    work(); // the calling thread is a worker too
    for (std::thread &t : pool) t.join();
    return !cancel.load(std::memory_order_relaxed);
}

std::uint32_t *pixelsOf(QImage &image)
{
    // Format_RGB32 rows are exactly width * 4 bytes, so the image is one
    // contiguous 0xAARRGGBB buffer and the back-ends can write into it.
    return reinterpret_cast<std::uint32_t *>(image.bits());
}

} // namespace

RenderResult FractalRenderer::renderCpu(const FractalParams &p, bool multiThreaded, const std::atomic<bool> &cancel)
{
    const int ss = p.supersample;
    const Grid g = Grid::of(p);
    const int threads = multiThreaded ? static_cast<int>(std::max(1u, std::thread::hardware_concurrency())) : 1;

    RenderResult r;
    r.image = QImage(p.width, p.height, QImage::Format_RGB32);
    r.backendName = backendName(multiThreaded ? Backend::CpuMulti : Backend::CpuSingle);
    std::uint32_t *out = pixelsOf(r.image);

    const auto t0 = std::chrono::steady_clock::now();

    std::uint32_t *target = out;
    if (ss > 1) {
        m_hiRes.resize(static_cast<std::size_t>(g.width) * g.height);
        target = m_hiRes.data();
    }
    if (!renderRows(p, g, target, threads, cancel)) {
        r.cancelled = true;
        return r;
    }
    if (ss > 1) { // part of the work, so inside the timing
        for (int y = 0; y < p.height; ++y)
            for (int x = 0; x < p.width; ++x)
                out[static_cast<std::size_t>(y) * p.width + x] = averageBlock(m_hiRes.data(), g.width, x * ss, y * ss, ss);
    }

    r.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    r.ok = true;
    return r;
}

RenderResult FractalRenderer::renderCuda([[maybe_unused]] const FractalParams &p)
{
    RenderResult r;
    r.backendName = backendName(Backend::Cuda);
#ifdef HAVE_CUDA
    r.image = QImage(p.width, p.height, QImage::Format_RGB32);
    std::string error;
    r.ok = cuda::render(p, pixelsOf(r.image), r.milliseconds, error);
    if (!r.ok) r.error = QString::fromStdString(error);
#else
    r.error = QStringLiteral("built without CUDA");
#endif
    return r;
}

RenderResult FractalRenderer::render(const FractalParams &p, Backend backend, const std::atomic<bool> &cancel)
{
    switch (backend) {
    case Backend::CpuSingle: return renderCpu(p, false, cancel);
    case Backend::CpuMulti:  return renderCpu(p, true, cancel);
    case Backend::Cuda:      return renderCuda(p);
    }
    return {};
}

bool FractalRenderer::cudaSupported()
{
#ifdef HAVE_CUDA
    return cuda::available();
#else
    return false;
#endif
}

QString FractalRenderer::backendName(Backend b)
{
    switch (b) {
    case Backend::CpuSingle: return QStringLiteral("CPU (single-threaded)");
    case Backend::CpuMulti:  return QStringLiteral("CPU (multi-threaded)");
    case Backend::Cuda:      return QStringLiteral("CUDA (GPU)");
    }
    return QStringLiteral("unknown");
}

} // namespace fr
