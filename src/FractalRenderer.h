// Dispatches a render to the chosen back-end and owns the reusable buffers.
#pragma once

#include "Types.h"

#include <QImage>
#include <QString>

#include <atomic>
#include <cstdint>
#include <vector>

namespace fr {

enum class Backend { CpuSingle, CpuMulti, Cuda };

struct RenderResult {
    QImage image;
    double milliseconds = 0.0;
    QString backendName;
    QString error;             // set when ok == false and not cancelled
    bool ok = false;
    bool cancelled = false;
};

// Not thread-safe by itself: the single instance lives on the worker thread
// (RenderWorker) and is never touched from the GUI thread.
class FractalRenderer {
public:
    // Renders `p` with `backend`. CPU renders poll `cancel` between rows and
    // return early with cancelled == true when it becomes set.
    [[nodiscard]] RenderResult render(const FractalParams &p, Backend backend, const std::atomic<bool> &cancel);

    [[nodiscard]] static bool cudaSupported();
    [[nodiscard]] static QString backendName(Backend b);

private:
    std::vector<std::uint32_t> m_hiRes; // super-sampled image, (w*ss) x (h*ss)

    RenderResult renderCpu(const FractalParams &p, bool multiThreaded, const std::atomic<bool> &cancel);
    RenderResult renderCuda(const FractalParams &p);
};

} // namespace fr
