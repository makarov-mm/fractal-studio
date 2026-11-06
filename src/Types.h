// Plain data shared by the Qt host code and the CUDA device code. This header
// (and everything it includes) must stay Qt-free so nvcc can compile it.
#pragma once

#include <cstdint>

// Marks a function as callable from both host and device code. Expands to
// nothing under a normal C++ compiler, so the shared math is ordinary C++.
#ifdef __CUDACC__
#define FR_HD __host__ __device__
#else
#define FR_HD
#endif

namespace fr {

enum class FractalType : int { Mandelbrot, Julia, BurningShip, Tricorn, Multibrot };

inline constexpr const char *kFractalNames[] = {"Mandelbrot", "Julia", "Burning Ship", "Tricorn", "Multibrot"};

// Palette order matches fr::colorize() in ColorMap.h.
inline constexpr const char *kPaletteNames[] = {"Electric", "Fire", "Ocean", "Twilight", "Neon", "Grayscale"};
inline constexpr int kPaletteCount = 6;

// Everything a render needs. Passed by value to the CUDA kernel, so it stays
// a trivially copyable aggregate.
struct FractalParams {
    int width = 800;
    int height = 600;
    double centerX = -0.5;         // center of the view in the complex plane
    double centerY = 0.0;
    double spanX = 3.5;            // horizontal extent of the view
    int maxIter = 500;

    FractalType type = FractalType::Mandelbrot;
    double juliaCX = -0.8;         // Julia constant (type == Julia only)
    double juliaCY = 0.156;
    int power = 3;                 // Multibrot exponent, z^power + c

    int palette = 0;               // index into kPaletteNames
    float colorDensity = 1.0f;     // stretches / compresses the palette cycle
    float colorOffset = 0.0f;      // rotates the palette, [0, 1)

    bool doublePrecision = false;  // float is fast; double allows deep zoom
    int supersample = 1;           // 1 = off, 2 = 2x2 ordered supersampling
};

// Horizontal extent of the view at zoom 1 for a fractal type.
FR_HD constexpr double defaultSpan(FractalType type)
{
    return type == FractalType::Julia ? 3.0 : 3.5;
}

} // namespace fr
