cmake_minimum_required(VERSION 3.24)
project(FractalStudio LANGUAGES CXX)

# The CUDA back-end is built whenever a CUDA compiler is found; without one
# the project silently becomes CPU-only (the GPU entry disappears from the
# UI). -DUSE_CUDA=OFF forces the CPU-only build.
option(USE_CUDA "Build the CUDA back-end if a CUDA compiler is available" ON)

# Target GPU architecture: 89 = Ada (RTX 40xx), 86 = Ampere (RTX 30xx),
# 75 = Turing (RTX 20xx), native = whatever GPU this machine has.
set(CUDA_ARCH "89" CACHE STRING "CUDA compute capability")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

set(HAVE_CUDA OFF)
if(USE_CUDA)
    include(CheckLanguage)
    check_language(CUDA)
    if(CMAKE_CUDA_COMPILER)
        enable_language(CUDA)
        set(CMAKE_CUDA_STANDARD 20)
        set(CMAKE_CUDA_STANDARD_REQUIRED ON)
        set(HAVE_CUDA ON)
    else()
        message(STATUS "No CUDA compiler found: building the CPU back-ends only")
    endif()
endif()

add_executable(FractalStudio
    src/main.cpp
    src/MainWindow.cpp
    src/MainWindow.h
    src/FractalWidget.cpp
    src/FractalWidget.h
    src/FractalRenderer.cpp
    src/FractalRenderer.h
    src/RenderWorker.cpp
    src/RenderWorker.h
    src/Types.h
    src/ColorMap.h
    src/FractalMath.h
)
target_link_libraries(FractalStudio PRIVATE Qt6::Widgets)
set_target_properties(FractalStudio PROPERTIES WIN32_EXECUTABLE ON)

if(HAVE_CUDA)
    target_sources(FractalStudio PRIVATE src/CudaFractal.cu src/CudaFractal.h)
    target_compile_definitions(FractalStudio PRIVATE HAVE_CUDA)
    set_target_properties(FractalStudio PROPERTIES
        CUDA_ARCHITECTURES "${CUDA_ARCH}"
        CUDA_SEPARABLE_COMPILATION OFF)
endif()

if(MSVC)
    # The Qt sources contain UTF-8 string literals. nvcc gets its host flags
    # separately, so this applies to the C++ translation units only.
    target_compile_options(FractalStudio PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8 /W4>)
else()
    target_compile_options(FractalStudio PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
endif()

# Copy the Qt runtime next to the executable on Windows (best effort).
if(WIN32)
    find_program(WINDEPLOYQT_EXE windeployqt HINTS "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}")
    if(WINDEPLOYQT_EXE)
        add_custom_command(TARGET FractalStudio POST_BUILD
            COMMAND "${WINDEPLOYQT_EXE}" --no-translations "$<TARGET_FILE:FractalStudio>"
            COMMENT "Deploying the Qt runtime with windeployqt")
    endif()
endif()
