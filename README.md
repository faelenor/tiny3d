# tiny3d

[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](#building--testing)
[![Dependencies](https://img.shields.io/badge/dependencies-none-brightgreen.svg)](#key-features)
[![Platform](https://img.shields.io/badge/platform-embedded%20%7C%20desktop-informational.svg)](#building--testing)

A lightweight, zero-dependency C++20 Z-buffered 3D software renderer designed for embedded displays (ESP32 + LVGL canvases, raw framebuffers, or headless host rendering).

<p align="center">
  <img src="docs/demo.gif" alt="tiny3d rendered orbiting 3D scene" width="480"/>
</p>

*Rendered directly by [`examples/spinning_scene.cpp`](examples/spinning_scene.cpp) using `tiny3d::Renderer` with zero external graphics libraries.*

---

## Key Features

- **Zero external dependencies** — pure standard C++20 (`<cmath>`, `<cstdint>`, `<vector>`).
- **Direct framebuffer output** — renders into caller-owned `ARGB8888` buffers with arbitrary row stride (ideal for LVGL `lv_draw_buf_t` or PSRAM canvases).
- **Flat, Gouraud & Blinn-Phong shading** — built-in camera-relative 3-point studio lighting with Z-buffer occlusion.
- **Rich geometric primitives** — boxes (with optional edge outlines), cylinders, hollow cylinders (bores), hex prisms, 3D rings, arrows, and Liang-Barsky viewport-clipped 3D lines.
- **Host-testable** — compiles identically on macOS/Linux/Windows for rapid preview iteration and unit testing.

## Quick Start

```cpp
#include "tiny3d/Renderer.h"
#include <vector>

std::vector<uint32_t> fb(320 * 240, 0);
tiny3d::Renderer renderer;

tiny3d::Camera cam;
cam.position = {-6.0f, -7.0f, 5.5f};
cam.target   = {0.0f, 0.0f, 0.5f};
cam.fovYDeg  = 28.0f;

renderer.BeginFrame(fb.data(), 320, 240, 320 * 4, cam, tiny3d::PackARGB(255, 16, 22, 30));

const tiny3d::Material steel{{190, 204, 220}, 0.55f, 32.0f, 0.65f};
renderer.DrawBox({-1.5f, -1.5f, 0.0f}, {1.5f, 1.5f, 0.6f}, steel);
renderer.DrawCylinder(0.0f, 0.0f, 0.6f, 2.0f, 0.45f, 24, steel);
renderer.DrawRing3D(0.0f, 0.0f, 0.62f, 0.9f, 28, tiny3d::PackARGB(255, 80, 220, 140), 2);
```

## Examples

- **[`examples/spinning_scene.cpp`](examples/spinning_scene.cpp)** — renders the orbiting machined-block + hollow-bore + probe scene shown above to PPM frames.

```sh
cmake -S . -B build -DTINY3D_BUILD_EXAMPLES=ON
cmake --build build
./build/tiny3d_spinning_scene        # renders frame_00.ppm
```

## Building & Testing

```sh
cmake -S . -B build -DTINY3D_BUILD_TESTS=ON -DTINY3D_BUILD_EXAMPLES=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

### Integrating via CMake

```cmake
add_subdirectory(libs/tiny3d)
target_link_libraries(my_app PRIVATE tiny3d::tiny3d)
```
