// Renders a CNC workshop fixture scene: walnut router spoilboard (Wood), anodized red clamps
// (Brushed), machined steel vise jaws (Brushed), and turned copper/stainless pins (Turned)
// under dramatic low-angle front-right studio lighting.
// Usage:
//   ./tiny3d_workshop_bench [out_path.ppm]

#include "tiny3d/Renderer.h"

#include <cstdio>
#include <string>
#include <vector>

namespace
{
    bool WritePpm(const std::string& path, const uint32_t* argb, int width, int height)
    {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        std::fprintf(f, "P6\n%d %d\n255\n", width, height);
        std::vector<uint8_t> row(static_cast<size_t>(width) * 3);
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const uint32_t px = argb[y * width + x];
                row[static_cast<size_t>(x) * 3 + 0] = static_cast<uint8_t>((px >> 16) & 0xFF);
                row[static_cast<size_t>(x) * 3 + 1] = static_cast<uint8_t>((px >> 8) & 0xFF);
                row[static_cast<size_t>(x) * 3 + 2] = static_cast<uint8_t>(px & 0xFF);
            }
            std::fwrite(row.data(), 1, row.size(), f);
        }
        std::fclose(f);
        return true;
    }
}

int main(int argc, char** argv)
{
    const std::string outPath = (argc > 1) ? argv[1] : "workshop_bench.ppm";

    constexpr int kW = 480;
    constexpr int kH = 320;
    std::vector<uint32_t> fb(static_cast<size_t>(kW) * kH, 0);

    tiny3d::Renderer r;
    r.SetShading(tiny3d::Shading::Phong);

    // Dramatic front-right key light with deep ambient for strong metallic contrast
    tiny3d::LightRig rig;
    rig.keyOffset         = {0.64f,  0.62f, 0.44f};
    rig.fillOffset        = {0.18f, -0.92f, 0.32f};
    rig.keySpecOffset     = {0.78f,  0.58f, 0.02f};
    rig.keyIntensity      = 0.96f;
    rig.fillIntensity     = 0.22f;
    rig.fillSpecIntensity = 0.26f;
    rig.ambientBase       = 0.10f;
    rig.ambientSky        = 0.12f;
    r.SetLightRig(rig);

    tiny3d::Camera cam;
    cam.position = {-6.8f, -8.2f, 6.2f};
    cam.target   = {0.0f, 0.0f, 0.65f};
    cam.fovYDeg  = 27.0f;

    r.BeginFrame(fb.data(), kW, kH, kW * 4, cam, tiny3d::PackARGB(255, 14, 18, 25));

    // Materials
    const tiny3d::Material walnut{{164, 108, 64},  0.04f, 12.0f, 0.12f, tiny3d::SurfacePattern::Wood,    1.20f, 0.26f};
    const tiny3d::Material maple{{218, 178, 126},  0.05f, 16.0f, 0.14f, tiny3d::SurfacePattern::Wood,    1.45f, 0.20f};
    const tiny3d::Material redClamp{{214, 56, 52}, 0.62f, 48.0f, 0.95f, tiny3d::SurfacePattern::Brushed, 1.80f, 0.12f};
    const tiny3d::Material steel{{186, 198, 212},  0.86f, 64.0f, 1.35f, tiny3d::SurfacePattern::Brushed, 1.75f, 0.12f};
    const tiny3d::Material copper{{236, 134, 78},  0.88f, 64.0f, 1.40f, tiny3d::SurfacePattern::Turned,  2.20f, 0.10f};
    const tiny3d::Material gunmetal{{64, 74, 88},  0.76f, 48.0f, 1.05f, tiny3d::SurfacePattern::Brushed, 2.00f, 0.10f};

    // Walnut workbench slab
    r.DrawBox({-2.6f, -2.0f, 0.0f}, {2.6f, 2.0f, 0.45f}, walnut, true, tiny3d::PackARGB(255, 28, 20, 14));

    // Maple workpiece clamped in the middle
    r.DrawBox({-1.35f, -1.05f, 0.45f}, {1.35f, 1.05f, 0.95f}, maple, true, tiny3d::PackARGB(255, 58, 44, 28));

    // Pair of anodized red hold-down clamps + gunmetal hex bolts
    r.DrawBox({-2.25f, -0.38f, 0.85f}, {-1.05f, 0.38f, 1.12f}, redClamp, true);
    r.DrawBox({-2.25f, -0.38f, 0.45f}, {-1.75f, 0.38f, 0.85f}, gunmetal, true);
    r.DrawHexPrism(-1.55f, 0.0f, 1.12f, 1.38f, 0.24f, steel, true);

    r.DrawBox({1.05f, -0.38f, 0.85f}, {2.25f, 0.38f, 1.12f}, redClamp, true);
    r.DrawBox({1.75f, -0.38f, 0.45f}, {2.25f, 0.38f, 0.85f}, gunmetal, true);
    r.DrawHexPrism(1.55f, 0.0f, 1.12f, 1.38f, 0.24f, steel, true);

    // Turned copper boss & stainless alignment pins seated on the maple stock
    r.DrawCylinder(-0.35f, 0.15f, 0.95f, 1.75f, 0.48f, 32, copper, true, false);
    r.DrawCylinder(0.65f, -0.40f, 0.95f, 1.85f, 0.22f, 24, steel, true, false);
    r.DrawCylinder(0.65f,  0.48f, 0.95f, 1.55f, 0.18f, 24, steel, true, false);

    // Subtle pocket toolpath outline on top of the maple stock
    r.DrawRing3D(-0.35f, 0.15f, 0.98f, 0.66f, 36, tiny3d::PackARGB(255, 64, 224, 255), 2);

    if (!WritePpm(outPath, fb.data(), kW, kH))
    {
        std::fprintf(stderr, "Failed to write %s\n", outPath.c_str());
        return 1;
    }
    std::printf("Wrote %s (%dx%d)\n", outPath.c_str(), kW, kH);
    return 0;
}
