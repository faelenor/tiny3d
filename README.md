# tiny3d

A lightweight, dependency-free C++20 Z-buffered 3D software renderer designed for embedded displays (e.g. ESP32 + LVGL canvases, framebuffers, or headless host rendering).

## Features
- Zero external dependencies (standard C++20 only).
- Renders directly into caller-owned `ARGB8888` pixel buffers with arbitrary row stride.
- Flat and Gouraud-shaded triangles with 3-point metallic studio lighting and Z-buffer occlusion.
- Built-in primitives: boxes, cylinders, hollow cylinders, hex prisms, 3D rings, arrows, and Liang-Barsky viewport-clipped 3D lines.

## Building & Testing
```sh
cmake -S . -B build -DTINY3D_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```
