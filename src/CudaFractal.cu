// GPU back-end: one thread per (sub)pixel runs the shared fr::renderPixel()
// pipeline and writes the final color. The kernel is instantiated per
// floating-point type and per fractal type, so the device loop has no
// runtime branches on the parameters. The double instantiation shows how
// heavily FP64 is throttled on consumer GPUs (typically 1:32 - 1:64).

#include "CudaFractal.h"
#include "FractalMath.h"

#include <cuda_runtime.h>

#include <cstddef>

namespace fr::cuda {

namespace {

// Device buffers grown on demand, so no cudaMalloc happens per frame.
struct DeviceBuffer {
    std::uint32_t *ptr = nullptr;
    std::size_t capacity = 0;

    cudaError_t reserve(std::size_t count)
    {
        if (count <= capacity) return cudaSuccess;
        release();
        const cudaError_t err = cudaMalloc(&ptr, count * sizeof(std::uint32_t));
        if (err != cudaSuccess) {
            ptr = nullptr;
            return err;
        }
        capacity = count;
        return cudaSuccess;
    }

    void release()
    {
        if (ptr) cudaFree(ptr);
        ptr = nullptr;
        capacity = 0;
    }
};

DeviceBuffer g_hiRes;  // (super-sampled) render target
DeviceBuffer g_final;  // down-sampled image, used only when supersampling

template <typename T, FractalType Type>
__global__ void fractalKernel(std::uint32_t *out, FractalParams p, Grid g)
{
    const int px = blockIdx.x * blockDim.x + threadIdx.x;
    const int py = blockIdx.y * blockDim.y + threadIdx.y;
    if (px >= g.width || py >= g.height) return;
    out[py * g.width + px] = renderPixel<T, Type>(p, g, px, py);
}

// Box-filters the super-sampled buffer down to display resolution on the
// device, so the PCIe transfer stays at 1x regardless of the factor.
__global__ void downsampleKernel(const std::uint32_t *hi, std::uint32_t *out, int outWidth, int outHeight, int ss)
{
    const int x = blockIdx.x * blockDim.x + threadIdx.x;
    const int y = blockIdx.y * blockDim.y + threadIdx.y;
    if (x >= outWidth || y >= outHeight) return;
    out[y * outWidth + x] = averageBlock(hi, outWidth * ss, x * ss, y * ss, ss);
}

template <typename T>
void launch(const FractalParams &p, const Grid &g, dim3 grid, dim3 block, std::uint32_t *out)
{
    switch (p.type) {
    case FractalType::Julia:       fractalKernel<T, FractalType::Julia><<<grid, block>>>(out, p, g); break;
    case FractalType::BurningShip: fractalKernel<T, FractalType::BurningShip><<<grid, block>>>(out, p, g); break;
    case FractalType::Tricorn:     fractalKernel<T, FractalType::Tricorn><<<grid, block>>>(out, p, g); break;
    case FractalType::Multibrot:   fractalKernel<T, FractalType::Multibrot><<<grid, block>>>(out, p, g); break;
    default:                       fractalKernel<T, FractalType::Mandelbrot><<<grid, block>>>(out, p, g); break;
    }
}

bool fail(cudaError_t err, const char *where, std::string &error)
{
    error = std::string(where) + ": " + cudaGetErrorString(err);
    return false;
}

} // namespace

bool available()
{
    int n = 0;
    return cudaGetDeviceCount(&n) == cudaSuccess && n > 0;
}

bool render(const FractalParams &p, std::uint32_t *pixels, double &elapsedMs, std::string &error)
{
    const int ss = p.supersample;
    const Grid g = Grid::of(p);
    const std::size_t hiCount = static_cast<std::size_t>(g.width) * g.height;
    const std::size_t finalCount = static_cast<std::size_t>(p.width) * p.height;

    if (cudaError_t err = g_hiRes.reserve(hiCount); err != cudaSuccess) return fail(err, "cudaMalloc", error);
    if (ss > 1)
        if (cudaError_t err = g_final.reserve(finalCount); err != cudaSuccess) return fail(err, "cudaMalloc", error);
    std::uint32_t *finalBuf = (ss > 1) ? g_final.ptr : g_hiRes.ptr;

    const dim3 block(16, 16);
    const dim3 grid((g.width + block.x - 1) / block.x, (g.height + block.y - 1) / block.y);

    cudaEvent_t start, stop;
    cudaEventCreate(&start);
    cudaEventCreate(&stop);

    // The events bracket the kernels and the device-to-host copy: the
    // reported time is the time to obtain a displayable image on the host.
    cudaEventRecord(start);
    if (p.doublePrecision)
        launch<double>(p, g, grid, block, g_hiRes.ptr);
    else
        launch<float>(p, g, grid, block, g_hiRes.ptr);

    if (ss > 1) {
        const dim3 dgrid((p.width + block.x - 1) / block.x, (p.height + block.y - 1) / block.y);
        downsampleKernel<<<dgrid, block>>>(g_hiRes.ptr, g_final.ptr, p.width, p.height, ss);
    }
    cudaError_t err = cudaMemcpy(pixels, finalBuf, finalCount * sizeof(std::uint32_t), cudaMemcpyDeviceToHost);
    cudaEventRecord(stop);
    cudaEventSynchronize(stop);

    float ms = 0.0f;
    cudaEventElapsedTime(&ms, start, stop);
    elapsedMs = ms;
    cudaEventDestroy(start);
    cudaEventDestroy(stop);

    // A failed kernel launch surfaces through the copy or the sticky error.
    if (err == cudaSuccess) err = cudaGetLastError();
    if (err != cudaSuccess) return fail(err, "render", error);
    return true;
}

void shutdown()
{
    g_hiRes.release();
    g_final.release();
}

} // namespace fr::cuda
