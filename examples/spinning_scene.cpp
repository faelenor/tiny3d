// Renders a shaded 3D scene using tiny3d::Renderer and writes PPM image frame(s).
// Usage:
//   ./spinning_scene                    # writes frame_00.ppm (single hero frame)
//   ./spinning_scene 36 out_dir         # writes 36 orbiting frames for GIF creation

#include "tiny3d/Renderer.h"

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

    void RenderScene(tiny3d::Renderer& r, std::vector<uint32_t>& fb, int w, int h, float angleRad)
    {
        const float radius = 9.2f;
        tiny3d::Camera cam;
        cam.position = {radius * std::cos(angleRad), radius * std::sin(angleRad), 5.6f};
        cam.target   = {0.0f, 0.0f, 0.7f};
        cam.fovYDeg  = 28.0f;

        // Deep slate background
        r.BeginFrame(fb.data(), w, h, w * 4, cam, tiny3d::PackARGB(255, 16, 22, 30));

        // Subtle reference grid on Z = 0
        const uint32_t gridCol = tiny3d::PackARGB(255, 36, 48, 64);
        for (int i = -3; i <= 3; ++i)
        {
            const float v = static_cast<float>(i);
            r.DrawLine3D({-3.0f, v, 0.0f}, {3.0f, v, 0.0f}, gridCol, 1, 0.02f);
            r.DrawLine3D({v, -3.0f, 0.0f}, {v, 3.0f, 0.0f}, gridCol, 1, 0.02f);
        }

        // Machined aluminum base block
        const tiny3d::Material alu{{175, 192, 212}, 0.55f, 32.0f, 0.65f};
        r.DrawBox({-2.0f, -1.6f, 0.0f}, {2.0f, 1.6f, 0.55f}, alu, true, tiny3d::PackARGB(255, 28, 38, 50));

        // Anodized hollow cylinder boss on top
        const tiny3d::Material blueOuter{{72, 148, 232}, 0.45f, 28.0f, 0.60f};
        const tiny3d::Material blueInner{{42, 92, 152}, 0.35f, 18.0f, 0.40f};
        r.DrawHollowCylinder(-0.55f, 0.0f, 0.55f, 1.55f, 0.65f, 0.95f, 0.55f, 28, blueOuter, blueInner);

        // Brass hex nut beside the boss
        const tiny3d::Material brass{{225, 178, 72}, 0.65f, 40.0f, 0.75f};
        r.DrawHexPrism(1.15f, -0.55f, 0.55f, 1.10f, 0.52f, brass, true);

        // Hovering metallic probe cylinder + animated indicator ring
        const float bob = 0.22f * std::sin(angleRad * 2.0f);
        const tiny3d::Material steel{{215, 222, 230}, 0.75f, 48.0f, 0.85f};
        const tiny3d::Material tipMat{{235, 75, 65}, 0.30f, 24.0f, 0.55f};
        r.DrawCylinder(-0.55f, 0.0f, 1.95f + bob, 2.95f + bob, 0.14f, 18, steel, true, true);
        r.DrawCylinder(-0.55f, 0.0f, 1.65f + bob, 1.95f + bob, 0.20f, 18, tipMat, true, true);
        r.DrawRing3D(-0.55f, 0.0f, 1.57f, 0.76f, 28, tiny3d::PackARGB(255, 80, 220, 140), 2);

        // XYZ coordinate triad arrows at corner
        const tiny3d::Vec3 origin{-2.6f, -2.2f, 0.05f};
        r.DrawArrow3D(origin, origin + tiny3d::Vec3{1.1f, 0.0f, 0.0f}, tiny3d::PackARGB(255, 240, 82, 82));
        r.DrawArrow3D(origin, origin + tiny3d::Vec3{0.0f, 1.1f, 0.0f}, tiny3d::PackARGB(255, 72, 210, 118));
        r.DrawArrow3D(origin, origin + tiny3d::Vec3{0.0f, 0.0f, 1.1f}, tiny3d::PackARGB(255, 82, 168, 255));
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

    for (int i = 0; i < frames; ++i)
    {
        const float angle = (frames == 1)
            ? -2.25f
            : (-2.25f + (2.0f * kPi * static_cast<float>(i) / static_cast<float>(frames)));
        RenderScene(renderer, fb, kW, kH, angle);

        char path[256];
        std::snprintf(path, sizeof(path), "%s/frame_%02d.ppm", outDir.c_str(), i);
        if (!WritePpm(path, fb.data(), kW, kH))
        {
            std::fprintf(stderr, "Failed to write %s\n", path);
            return 1;
        }
    }

    std::printf("Rendered %d frame(s) (%dx%d) into %s\n", frames, kW, kH, outDir.c_str());
    return 0;
}
