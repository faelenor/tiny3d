// Showcases tiny3d procedural surface patterns (Wood, Brushed, Turned) and an orbiting
// world-space LightRig with Blinn-Phong shading.
// Usage:
//   ./tiny3d_lighting_and_materials              # writes light_00.ppm
//   ./tiny3d_lighting_and_materials 24 out_dir   # writes 24 frames with an orbiting key light

#include "tiny3d/Renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
    constexpr float kPi = 3.14159265358979323846f;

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
    const int frames = (argc > 1) ? std::max(1, std::atoi(argv[1])) : 1;
    const std::string outDir = (argc > 2) ? argv[2] : ".";

    constexpr int kW = 480;
    constexpr int kH = 320;
    std::vector<uint32_t> fb(static_cast<size_t>(kW) * kH, 0);

    tiny3d::Renderer renderer;
    renderer.SetShading(tiny3d::Shading::Phong);

    tiny3d::Camera cam;
    cam.position = {-6.2f, -7.8f, 6.4f};
    cam.target   = {0.0f, 0.0f, 0.7f};
    cam.fovYDeg  = 28.0f;

    // Materials showcasing Wood, Brushed metal, and Turned metal patterns
    const tiny3d::Material wood{{176, 120, 72}, 0.05f, 14.0f, 0.14f, tiny3d::SurfacePattern::Wood, 1.25f, 0.24f};
    const tiny3d::Material brushedSteel{{178, 192, 208}, 0.72f, 48.0f, 1.05f, tiny3d::SurfacePattern::Brushed, 1.6f, 0.13f};
    const tiny3d::Material turnedBrass{{248, 190, 52}, 0.84f, 56.0f, 1.35f, tiny3d::SurfacePattern::Turned, 2.1f, 0.10f};
    const tiny3d::Material cobaltBore{{52, 128, 218}, 0.68f, 48.0f, 1.10f, tiny3d::SurfacePattern::Turned, 1.8f, 0.10f};
    const tiny3d::Material cobaltIn{{28, 76, 144}, 0.62f, 36.0f, 0.85f, tiny3d::SurfacePattern::Turned, 1.8f, 0.10f};

    for (int i = 0; i < frames; ++i)
    {
        const float t = (frames == 1) ? 0.62f : (static_cast<float>(i) / static_cast<float>(frames));
        const float lightAngle = 2.0f * kPi * t;

        // Animate a world-space key light orbiting around the fixed scene
        tiny3d::LightRig rig;
        rig.worldSpace        = true;
        rig.keyOffset         = {std::cos(lightAngle) * 0.85f, std::sin(lightAngle) * 0.85f, 0.55f};
        rig.keySpecOffset     = {std::cos(lightAngle) * 0.95f, std::sin(lightAngle) * 0.95f, -0.15f};
        rig.fillOffset        = {-std::cos(lightAngle) * 0.70f, -std::sin(lightAngle) * 0.70f, 0.40f};
        rig.keyIntensity      = 0.92f;
        rig.fillIntensity     = 0.30f;
        rig.fillSpecIntensity = 0.22f;
        renderer.SetLightRig(rig);

        renderer.BeginFrame(fb.data(), kW, kH, kW * 4, cam, tiny3d::PackARGB(255, 16, 22, 30));

        // Hardwood router stock slab
        renderer.DrawBox({-2.2f, -1.6f, 0.0f}, {2.2f, 1.6f, 0.50f}, wood, true, tiny3d::PackARGB(255, 28, 22, 16));
        // Brushed steel block
        renderer.DrawBox({-1.8f, -1.1f, 0.50f}, {-0.5f, 0.2f, 1.05f}, brushedSteel, true);
        // Turned anodized hollow cylinder
        renderer.DrawHollowCylinder(0.85f, 0.35f, 0.50f, 1.35f, 0.60f, 0.75f, 0.42f, 32, cobaltBore, cobaltIn);
        // Turned brass cylinder
        renderer.DrawCylinder(0.55f, -0.85f, 0.50f, 1.20f, 0.46f, 28, turnedBrass, true, false);

        char path[256];
        std::snprintf(path, sizeof(path), "%s/light_%02d.ppm", outDir.c_str(), i);
        if (!WritePpm(path, fb.data(), kW, kH))
        {
            std::fprintf(stderr, "Failed to write %s\n", path);
            return 1;
        }
    }

    std::printf("Rendered %d frame(s) into %s\n", frames, outDir.c_str());
    return 0;
}
