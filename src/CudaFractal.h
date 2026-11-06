// Host-side interface of the CUDA back-end, implemented in CudaFractal.cu.
// Qt-free, so it can be included from both host and device translation units.
#pragma once

#include "Types.h"

#include <cstdint>
#include <string>

namespace fr::cuda {

// True if at least one CUDA-capable device is present.
bool available();

// Renders the fractal on the GPU into `pixels` (width * height values of
// 0xAARRGGBB). Supersampling and down-sampling both run on the device, so
// the device-to-host copy is always just the final image. `elapsedMs`
// receives the GPU time (kernels + copy). On failure returns false with a
// description in `error`.
bool render(const FractalParams &p, std::uint32_t *pixels, double &elapsedMs, std::string &error);

// Releases the persistent device buffers (called at shutdown).
void shutdown();

} // namespace fr::cuda
