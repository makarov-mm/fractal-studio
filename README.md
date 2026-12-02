# Fractal Studio — CPU vs CUDA

[![license MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)
![C++ 23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white)
![CUDA optional](https://img.shields.io/badge/CUDA-optional-76B900?logo=nvidia&logoColor=white)

[![GitHub Sponsors](https://img.shields.io/github/sponsors/makarov-mm?style=flat&logo=github)](https://github.com/sponsors/makarov-mm)
[![LinkedIn](https://img.shields.io/badge/LinkedIn-0A66C2?logo=linkedin&logoColor=white)](https://www.linkedin.com/in/makarov-mm/)
[![Threads](https://img.shields.io/badge/Threads-000000?logo=threads&logoColor=white)](https://www.threads.net/@m.m.makarov)
[![Instagram](https://img.shields.io/badge/Instagram-E4405F?logo=instagram&logoColor=white)](https://www.instagram.com/m.m.makarov/)

An interactive escape-time fractal explorer built with **Qt 6 (C++23)** that
runs the *same* computation on three different back-ends and compares their
performance live in the UI:

- **CPU (single-threaded)** — a straightforward baseline
- **CPU (multi-threaded)** — the same math parallelized over rows with `std::thread`
- **CUDA (GPU)** — one thread per pixel, computed, colored and down-sampled on the GPU

All back-ends share one per-pixel pipeline (`FractalMath.h` + `ColorMap.h`),
so their output is **pixel-for-pixel identical** — what you compare is speed,
not results.

![screenshot](screenshot.png)

## Features

- **Five fractals**: Mandelbrot, Julia (adjustable constant `c`),
  Burning Ship, Tricorn, and Multibrot `z^n + c` with adjustable exponent
- **Right-click on the Mandelbrot set to pick a Julia constant** — the app
  switches to the Julia set seeded at the point under the cursor
- **Asynchronous rendering** on a worker thread: the UI never blocks, even on
  multi-second CPU renders. During zoom/pan a quick half-resolution preview is
  shown, then the view settles to a sharp full-resolution frame. Requests are
  coalesced latest-wins, and a CPU render that has been overtaken by a newer
  request is abandoned at the next row instead of running to completion
- **High-DPI aware**: the image is rendered at the screen's device resolution
  and shown 1:1, so it is sharp on Retina / 4K displays
- **float / double precision toggle** for every back-end. `float` is fast but
  bottoms out around span 1e-5; `double` reaches ~1e-13 — and on a consumer
  GPU the benchmark makes the FP64 throttling (~1:64) plainly visible
- **2×2 supersampling** — on the GPU both the render and the box-filter
  down-sample run on the device, so the PCIe transfer stays at 1× regardless
- Six palettes (Electric / Fire / Ocean / Twilight / Neon / Grayscale) with
  **density** and **offset** sliders for live palette tuning
- **PNG export** at 1× / 2× / 4× of the view size, always antialiased,
  rendered off the GUI thread
- **Benchmark all back-ends**: 3 runs each, best time and speedup vs the
  single-threaded CPU baseline, streamed to the UI progressively
- Live status bar: complex coordinate under the cursor and zoom magnification
- Mouse-wheel zoom (toward the cursor), drag-to-pan, keyboard shortcuts
  (Ctrl+B benchmark, Ctrl+R reset view, Ctrl+E export)
- Dark Fusion theme for clean screenshots

## Requirements

- **Qt 6** (Widgets module)
- **CMake 3.24+**
- A C++23 compiler (MSVC 2022 17.13+ / GCC 13+ / Clang 16+)
- For the GPU back-end: **NVIDIA CUDA Toolkit 12+** and an NVIDIA GPU. Without
  the toolkit the project configures itself as CPU-only; the GPU entry simply
  disappears from the UI

## Building a Visual Studio solution (Windows)

CMake configures Qt's MOC step, the CUDA build and all include/lib paths:

1. Open `generate_vs_solution.bat`, set `QT_DIR` to your Qt installation
   (e.g. `C:\Qt\6.7.2\msvc2022_64`), and save.
2. Double-click `generate_vs_solution.bat`. It produces `build\FractalStudio.sln`
   for the newest installed Visual Studio (2022 or 2026).
3. Open `build\FractalStudio.sln`, set **FractalStudio** as the startup project,
   choose **Release | x64**, and build.

The project targets architecture `sm_89` (RTX 40xx / Ada) by default. Change it
by editing `CUDA_ARCH` in the `.bat` (`86` for Ampere, `75` for Turing, or
`native` for whatever GPU the build machine has).

### Alternative: open the folder directly

Visual Studio can open the project as a CMake folder: **File → Open → Folder…**
and pick the project root. `CMakePresets.json` provides *cuda* and *cpu*
configurations (adjust the Qt path inside the preset first).

### Alternative: command line

```powershell
cmake -B build -S . -DCMAKE_PREFIX_PATH="C:/Qt/6.x.x/msvc2022_64" -DCUDA_ARCH=89
cmake --build build --config Release
```

## Building without CUDA (CPU only)

This happens automatically when no CUDA compiler is found, and is how the
project builds on macOS. To force it:

```powershell
cmake -B build -S . -DUSE_CUDA=OFF -DCMAKE_PREFIX_PATH="C:/Qt/6.x.x/msvc2022_64"
cmake --build build --config Release
```

## Usage

1. Pick a fractal and a palette; tune the palette with the density/offset sliders.
2. Scroll to zoom in/out; drag to pan. A fast preview keeps interaction fluid,
   then the image sharpens automatically.
3. Right-click anywhere on the Mandelbrot set to explore the Julia set of that point.
4. Switch **Backend** and **Precision** to see each configuration's render time.
5. Click **Benchmark all backends** (Ctrl+B) for a best-of-3 summary with speedups.
6. **Export PNG…** (Ctrl+E) saves an antialiased image at up to 4× the view size.

## Architecture

```
GUI thread                          worker thread (QThread)
──────────                          ───────────────────────
MainWindow ── renderJob ──────────▶ RenderWorker
    ▲          benchmarkJob             │ owns FractalRenderer
    │          exportJob                │
    └── renderDone / benchmarkLine ◀────┘
        (queued signals)                 ├─ CPU: renderRows<T, Type>() over std::thread workers
                                         └─ CUDA: fractalKernel<T, Type><<<...>>>
                                                  + downsampleKernel on device
```

```
src/Types.h            FractalParams, enums, palette names        (Qt-free, nvcc-safe)
src/ColorMap.h         smooth coloring, palettes, box filter      (Qt-free, nvcc-safe)
src/FractalMath.h      iterate<T, Type>(), renderPixel<T, Type>() (Qt-free, nvcc-safe)
src/CudaFractal.*      the GPU back-end behind a Qt-free interface
src/FractalRenderer.*  CPU back-ends, dispatch, QImage output
src/RenderWorker.*     the worker-thread object: render / benchmark / export jobs
src/FractalWidget.*    canvas: display, zoom / pan / hover gestures, high-DPI
src/MainWindow.*       parameter panel and the single-job-in-flight protocol
src/main.cpp           application entry point
```

- **At most one job is in flight.** While it runs, the newest request replaces
  the pending one; the running CPU render is told to give up. A preview frame
  that settles with nothing queued triggers the full-quality frame. A benchmark
  or export requested while a render runs starts once the worker is free.
- The shared headers compile under both a normal C++ compiler and nvcc. The
  `FR_HD` macro expands to `__host__ __device__` under nvcc and to nothing
  otherwise, so one `renderPixel<T, Type>()` implementation runs on both the
  CPU and the GPU.
- The iteration is templated on the floating-point type *and* the fractal
  type, so the inner loop is branch-free; each back-end instantiates the ten
  combinations and dispatches once per frame.
- The CPU back-ends hand out rows one at a time to the worker threads, so the
  expensive rows near the set spread evenly instead of landing on one thread.
- Coloring and down-sampling happen on the device: the GPU returns a finished
  image, and the reported time includes the kernels **and** the device-to-host
  copy — the time to get a displayable image.
- The CUDA and Qt layers are kept strictly separate (nvcc and Qt's MOC don't
  mix): the GPU code talks to the app through `CudaFractal.h` only.

## Possible improvements

- Perturbation theory + series approximation for arbitrarily deep zoom
- CUDA–OpenGL interop: render straight from GPU memory with no host copy
- Histogram-equalized coloring and palette import
- Zoom animation recording (frame sequence export)

## License

MIT — do whatever you like, no warranty.

## Support

If you found this project interesting or useful, you can [support my work on GitHub Sponsors](https://github.com/sponsors/makarov-mm).
