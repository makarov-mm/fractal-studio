// Smooth coloring shared by the CPU and CUDA back-ends, so both produce the
// same pixels. Qt-free; compiled by both the host compiler and nvcc.
#pragma once

#include "Types.h"

#include <cmath>
#include <cstdint>

namespace fr {

FR_HD inline std::uint32_t packRgb(int r, int g, int b)
{
    return 0xFF000000u | (static_cast<std::uint32_t>(r) << 16) | (static_cast<std::uint32_t>(g) << 8)
           | static_cast<std::uint32_t>(b);
}

// Fractional escape time: iteration count plus a smooth correction from the
// magnitude of the escaped z. `power` is the exponent of the iteration
// formula (2 for z^2 + c).
FR_HD inline float smoothValue(int iter, float zx, float zy, int power)
{
    float mag2 = zx * zx + zy * zy;
    if (mag2 < 1.0000001f) mag2 = 1.0000001f;         // keep log() in a safe domain
    const float logZn = 0.5f * logf(mag2);            // log|z|
    const float nu = logf(logZn / logf(2.0f)) / logf(static_cast<float>(power));
    return static_cast<float>(iter) + 1.0f - nu;
}

// Maps a cyclic parameter t in [0, 1) to a color of the chosen palette.
FR_HD inline std::uint32_t colorize(float t, int palette)
{
    constexpr float kTau = 6.28318530718f;
    float r, g, b;
    switch (palette) {
    case 1: // fire
        r = fminf(1.0f, t * 3.0f);
        g = fminf(1.0f, fmaxf(0.0f, t * 3.0f - 1.0f));
        b = fminf(1.0f, fmaxf(0.0f, t * 3.0f - 2.0f));
        break;
    case 2: // ocean
        r = t * t;
        g = t;
        b = sqrtf(fmaxf(0.0f, t));
        break;
    case 3: // twilight (purple-orange)
        r = 0.5f + 0.5f * cosf(kTau * t);
        g = 0.5f + 0.5f * cosf(kTau * (t + 0.10f) + 1.0f);
        b = 0.5f + 0.5f * cosf(kTau * (t + 0.20f) + 2.0f);
        break;
    case 4: // neon (green-magenta)
        r = 0.5f + 0.5f * cosf(kTau * (t + 0.30f));
        g = 0.5f + 0.5f * cosf(kTau * (t + 0.90f));
        b = 0.5f + 0.5f * cosf(kTau * (2.0f * t + 0.60f));
        break;
    case 5: { // grayscale (triangle wave)
        const float s = t * 2.0f;
        r = g = b = (s < 1.0f) ? s : 2.0f - s;
        break;
    }
    default: // electric
        r = 0.5f + 0.5f * cosf(kTau * t);
        g = 0.5f + 0.5f * cosf(kTau * t + 2.094f);
        b = 0.5f + 0.5f * cosf(kTau * t + 4.188f);
        break;
    }
    const int ri = static_cast<int>(fminf(1.0f, fmaxf(0.0f, r)) * 255.0f + 0.5f);
    const int gi = static_cast<int>(fminf(1.0f, fmaxf(0.0f, g)) * 255.0f + 0.5f);
    const int bi = static_cast<int>(fminf(1.0f, fmaxf(0.0f, b)) * 255.0f + 0.5f);
    return packRgb(ri, gi, bi);
}

// From a finished iteration to a pixel: smooth value, density / offset,
// palette lookup. Points that never escaped are black.
FR_HD inline std::uint32_t shade(int iter, int maxIter, float zx, float zy, int power, int palette, float density,
                                 float offset)
{
    if (iter >= maxIter) return 0xFF000000u;
    const float mu = smoothValue(iter, zx, zy, power);
    float t = mu * 0.02f * density + offset;
    t -= floorf(t); // cyclic wrap into [0, 1)
    return colorize(t, palette);
}

// Box filter of an ss x ss block of 0xAARRGGBB pixels; the down-sampling
// step of both back-ends when supersampling is on.
FR_HD inline std::uint32_t averageBlock(const std::uint32_t *src, int srcWidth, int x0, int y0, int ss)
{
    int r = 0, g = 0, b = 0;
    for (int dy = 0; dy < ss; ++dy) {
        for (int dx = 0; dx < ss; ++dx) {
            const std::uint32_t c = src[(y0 + dy) * srcWidth + (x0 + dx)];
            r += static_cast<int>((c >> 16) & 0xFF);
            g += static_cast<int>((c >> 8) & 0xFF);
            b += static_cast<int>(c & 0xFF);
        }
    }
    const int n = ss * ss;
    return packRgb(r / n, g / n, b / n);
}

} // namespace fr
