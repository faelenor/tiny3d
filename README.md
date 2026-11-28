# tiny3d

[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](#building--testing)
[![Dependencies](https://img.shields.io/badge/dependencies-none-brightgreen.svg)](#key-features)
[![Platform](https://img.shields.io/badge/platform-embedded%20%7C%20desktop-informational.svg)](#building--testing)

A lightweight, zero-dependency C++20 Z-buffered 3D software renderer designed for embedded displays (ESP32 + LVGL canvases, raw framebuffers, or headless host rendering).

<p align="center">
  <img src="docs/demo.gif" alt="tiny3d rendered orbiting 3D scene" width="480"/>
</p>

*Rendered directly by [`examples/spinning_scene.cpp`](examples/spinning_scene.cpp) using `tiny3d::Renderer` with Blinn-Phong shading and procedural textures.*

---

## Key Features

- **Zero external dependencies** — pure standard C++20 (`<cmath>`, `<cstdint>`, `<vector>`).
- **Direct framebuffer output** — renders into caller-owned `ARGB8888` buffers with arbitrary row stride (ideal for LVGL `lv_draw_buf_t` or PSRAM canvases).
- **Flat, Gouraud & Blinn-Phong shading** — fixed-point Q14/Q16 scanline rasterizer with 16-bit inverted hyperbolic Z-buffer and configurable 3-point studio lighting.
- **Procedural surface textures** — zero-RAM fixed-point `Brushed`, `Turned`, and `Wood` patterns for flat plates, hex prisms, and cylinder caps.
- **Rich geometric primitives** — boxes (with optional edge outlines), cylinders, hollow cylinders (bores), hex prisms, 3D rings, arrows, and Liang-Barsky viewport-clipped 3D lines.
- **Host-testable** — compiles identically on macOS/Linux/Windows for rapid preview iteration and unit testing.

## Quick Start

```cpp
#include "tiny3d/Renderer.h"
#include <vector>

std::vector<uint32_t> fb(320 * 240, 0);
tiny3d::Renderer renderer;
renderer.SetShading(tiny3d::Shading::Phong);

tiny3d::Camera cam;
cam.position = {-6.0f, -7.0f, 5.5f};
cam.target   = {0.0f, 0.0f, 0.5f};
cam.fovYDeg  = 28.0f;

renderer.BeginFrame(fb.data(), 320, 240, 320 * 4, cam, tiny3d::PackARGB(255, 16, 22, 30));

const tiny3d::Material wood{{176, 120, 72}, 0.05f, 14.0f, 0.14f, tiny3d::SurfacePattern::Wood, 1.25f, 0.24f};
const tiny3d::Material brass{{248, 190, 52}, 0.84f, 56.0f, 1.35f, tiny3d::SurfacePattern::Turned, 2.0f, 0.10f};
renderer.DrawBox({-1.5f, -1.5f, 0.0f}, {1.5f, 1.5f, 0.6f}, wood);
renderer.DrawCylinder(0.0f, 0.0f, 0.6f, 1.8f, 0.45f, 24, brass);
renderer.DrawRing3D(0.0f, 0.0f, 0.62f, 0.9f, 28, tiny3d::PackARGB(255, 80, 220, 140), 2);
```

## Shading & Materials

Switch between fast vertex-interpolated **Gouraud** and per-pixel **Blinn-Phong** shading on curved primitives with `renderer.SetShading(tiny3d::Shading::Phong)`.

`tiny3d::Material` controls surface appearance:

| Field | Default | Meaning |
|---|---|---|
| `base` | `{180, 180, 180}` | Base `ColorRGB` albedo |
| `metallic` | `0.25f` | `0.0` dielectric (white specular) → `1.0` metal (albedo-tinted specular & Fresnel) |
| `shininess` | `24.0f` | Blinn-Phong exponent (quantized to fast integer tiers: `8`, `16`, `24`, `32`, `64`) |
| `specular` | `0.45f` | Specular highlight intensity (can exceed `1.0` for bright polished metals) |
| `pattern` | `SurfacePattern::None` | Procedural flat-surface texture (see below) |
| `patternScale` | `1.0f` | Spatial frequency multiplier in world units |
| `patternStrength` | `0.14f` | Grain contrast amplitude (`0.0`–`1.0`) |

### Procedural Surface Patterns

Flat faces (`DrawBox`, `DrawHexPrism`, cylinder caps, bore floors) support zero-RAM fixed-point procedural textures plus a subtle seamless light-direction sheen:

| `SurfacePattern` | Look | Best for |
|---|---|---|
| `None` | Solid flat fill (fastest) | Simple solid blocks, debug geometry |
| `Brushed` | Fine anisotropic linear grain | Brushed aluminum, brass plates, hex nuts |
| `Turned` | Concentric lathe / face-mill rings | Cylinder top caps, bosses, bore floors |
| `Wood` | Elongated growth rings + fine fibers | Hardwood / CNC router stock |

## Lighting (`LightRig`)

`tiny3d` uses a 3-point studio lighting model: a warm-white **key light**, a cool sky **fill light** (with a subtle secondary specular kicker on curved metal), and hemisphere **ambient** light.

Configure lights before `BeginFrame()` via `renderer.SetLightRig(rig)`:

```cpp
tiny3d::LightRig rig;
rig.keyOffset         = {0.68f,  0.54f, 0.52f}; // front-right key light
rig.fillOffset        = {0.24f, -0.88f, 0.36f}; // cool left fill
rig.keySpecOffset     = {0.82f,  0.52f, 0.04f}; // softbox specular angle
rig.keyIntensity      = 0.92f;
rig.fillIntensity     = 0.28f;
rig.fillSpecIntensity = 0.22f;
renderer.SetLightRig(rig);
```

### Camera-Relative vs. World-Space & Moving Lights

- **Camera-relative (`worldSpace = false`, default):** `keyOffset`, `fillOffset`, and `keySpecOffset` are expressed in the camera's horizontal basis `(towardCamera, cameraRight, worldZ)`. As the camera orbits a part, the studio rig follows smoothly so every angle stays well lit.
- **World-space (`worldSpace = true`):** Offsets are interpreted directly as world-space `(x, y, z)` light directions.
- **Animated / moving lights:** Because `BeginFrame()` precomputes the light vectors once per frame, updating `LightRig` each frame animates the lights at zero extra per-pixel cost:

```cpp
tiny3d::LightRig rig;
rig.worldSpace    = true;
rig.keyOffset     = {std::cos(angle) * 0.85f, std::sin(angle) * 0.85f, 0.55f};
rig.keySpecOffset = {std::cos(angle) * 0.95f, std::sin(angle) * 0.95f, -0.15f};
renderer.SetLightRig(rig);
renderer.BeginFrame(fb.data(), w, h, w * 4, cam);
```

## Examples

All examples compile standalone with zero external libraries and write `.ppm` frames directly from `tiny3d::Renderer`.

### 1. Orbiting CNC Scene (`examples/spinning_scene.cpp`)
Orbiting camera with the default camera-relative studio `LightRig`, `Shading::Phong`, `Brushed` aluminum plate & brass hex nut, `Turned` anodized hollow bore, and a counter-orbiting endmill (hero GIF at top).

### 2. Orbiting World-Space Light (`examples/lighting_and_materials.cpp`)
Fixed camera with a moving `worldSpace = true` `LightRig` sweeping around `Wood`, `Brushed` steel, and `Turned` anodized/brass parts:

<p align="center">
  <img src="docs/orbiting_light.gif" alt="Orbiting world-space light over wood, brushed steel, and turned metal" width="480"/>
</p>

### 3. Workshop Fixture Bench (`examples/workshop_bench.cpp`)
Dramatic low-angle front-right key light (`LightRig` with deep ambient) showcasing dark walnut & light maple `Wood`, anodized red `Brushed` hold-down clamps, steel hex bolts, and `Turned` copper & stainless pins:

<p align="center">
  <img src="docs/workshop_bench.png" alt="CNC workshop bench with walnut, maple, red clamps, and turned copper/steel pins" width="480"/>
</p>

### 4. Shading, Lighting & Texture Comparison (`examples/shading_comparison.cpp`)
Animated side-by-side render of 16/14-segment cylinders under a sweeping key light (rendered into a single shared framebuffer with custom row stride): **Left:** `Shading::Gouraud` (highlight pulses and jumps across vertices); **Middle:** `Shading::Phong` (smooth gliding per-pixel specular on the exact same mesh); **Right:** `Shading::Phong` + `Wood`/`Turned`/`Brushed` procedural textures:

<p align="center">
  <img src="docs/shading_comparison.gif" alt="Animated side-by-side comparison of Gouraud, Blinn-Phong, and Blinn-Phong with procedural textures" width="664"/>
</p>

```sh
cmake -S . -B build -DTINY3D_BUILD_EXAMPLES=ON
cmake --build build
./build/tiny3d_spinning_scene           # renders frame_00.ppm
./build/tiny3d_lighting_and_materials   # renders light_00.ppm
./build/tiny3d_workshop_bench           # renders workshop_bench.ppm
./build/tiny3d_shading_comparison       # renders compare_00.ppm (or pass: 48 out_dir)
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
