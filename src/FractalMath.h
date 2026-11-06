// The escape-time iteration and the per-pixel pipeline shared by every
// back-end. Qt-free; compiled by both the host compiler and nvcc.
//
// Everything is templated on the floating-point type (float for speed,
// double for deep zoom) and on the fractal type, so the inner loop contains
// no branches on runtime parameters.
#pragma once

#include "ColorMap.h"
#include "Types.h"

#include <cstdint>

namespace fr {

template <typename T>
FR_HD inline T absolute(T v)
{
    return v < T(0) ? -v : v;
}

// Runs the escape-time loop for one point. (cx, cy) is the additive constant,
// (zx, zy) the starting z; on return they hold the final z, which smooth
// coloring needs. Returns the iteration count; iter == maxIter means the
// point did not escape.
template <typename T, FractalType Type>
FR_HD inline int iterate(int power, int maxIter, T cx, T cy, T &zx, T &zy)
{
    constexpr T kBailout = T(65536.0);
    int iter = 0;
    while (iter < maxIter) {
        T nx, ny;
        if constexpr (Type == FractalType::BurningShip) {
            const T ax = absolute(zx), ay = absolute(zy);
            nx = ax * ax - ay * ay + cx;
            ny = T(2.0) * ax * ay + cy;
        } else if constexpr (Type == FractalType::Tricorn) {
            nx = zx * zx - zy * zy + cx;
            ny = T(-2.0) * zx * zy + cy;
        } else if constexpr (Type == FractalType::Multibrot) {
            // z^power by repeated complex multiplication (power is small).
            T wx = zx, wy = zy;
            for (int k = 1; k < power; ++k) {
                const T tx = wx * zx - wy * zy;
                wy = wx * zy + wy * zx;
                wx = tx;
            }
            nx = wx + cx;
            ny = wy + cy;
        } else { // Mandelbrot and Julia share z^2 + c
            nx = zx * zx - zy * zy + cx;
            ny = T(2.0) * zx * zy + cy;
        }
        zx = nx;
        zy = ny;
        if (zx * zx + zy * zy > kBailout) break;
        ++iter;
    }
    return iter;
}

// Exponent of the iteration formula, the log base of the smooth coloring.
FR_HD constexpr int effectivePower(FractalType type, int power)
{
    return type == FractalType::Multibrot ? power : 2;
}

// Geometry of one render target: the (super-sampled) pixel grid and the
// complex-plane extent of one pixel.
struct Grid {
    int width;
    int height;
    double scale; // complex units per pixel

    FR_HD static Grid of(const FractalParams &p)
    {
        const int w = p.width * p.supersample;
        return Grid{w, p.height * p.supersample, p.spanX / w};
    }
};

// Computes and shades the pixel (px, py) of the grid. This is the whole
// per-pixel pipeline; the CPU rows loop and the CUDA kernel both call it.
template <typename T, FractalType Type>
FR_HD inline std::uint32_t renderPixel(const FractalParams &p, const Grid &g, int px, int py)
{
    const T x0 = static_cast<T>(p.centerX + (px - g.width * 0.5) * g.scale);
    const T y0 = static_cast<T>(p.centerY + (py - g.height * 0.5) * g.scale);

    T zx, zy, cx, cy;
    if constexpr (Type == FractalType::Julia) {
        zx = x0;
        zy = y0;
        cx = static_cast<T>(p.juliaCX);
        cy = static_cast<T>(p.juliaCY);
    } else {
        zx = T(0);
        zy = T(0);
        cx = x0;
        cy = y0;
    }

    const int iter = iterate<T, Type>(p.power, p.maxIter, cx, cy, zx, zy);
    return shade(iter, p.maxIter, static_cast<float>(zx), static_cast<float>(zy), effectivePower(Type, p.power),
                 p.palette, p.colorDensity, p.colorOffset);
}

} // namespace fr
