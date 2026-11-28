// Renders a shaded 3D scene using tiny3d::Renderer and writes PPM image frame(s).
// Usage:
//   ./spinning_scene                    # writes frame_00.ppm (single hero frame)
//   ./spinning_scene 72 out_dir         # writes 72 orbiting frames for GIF creation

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

    void RenderScene(tiny3d::Renderer& r, std::vector<uint32_t>& fb, int w, int h, float t)
    {
        const float camAngle = -2.25f + 2.0f * kPi * t;
        const float radius = 9.4f;
        tiny3d::Camera cam;
        cam.position = {radius * std::cos(camAngle), radius * std::sin(camAngle), 5.8f};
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

        // Brushed aluminum base plate with procedural linear grain
        const tiny3d::Material alu{{168, 184, 202}, 0.28f, 20.0f, 0.25f, tiny3d::SurfacePattern::Brushed, 1.35f, 0.12f};
        r.DrawBox({-2.1f, -1.7f, 0.0f}, {2.1f, 1.7f, 0.55f}, alu, true, tiny3d::PackARGB(255, 28, 38, 50));

        // Turned anodized hollow cylinder boss on top
        const tiny3d::Material blueOuter{{68, 144, 228}, 0.55f, 48.0f, 0.90f, tiny3d::SurfacePattern::Turned, 1.80f, 0.10f};
        const tiny3d::Material blueInner{{38, 86, 148}, 0.45f, 32.0f, 0.65f, tiny3d::SurfacePattern::Turned, 1.80f, 0.10f};
        r.DrawHollowCylinder(-0.50f, 0.0f, 0.55f, 1.50f, 0.65f, 0.85f, 0.48f, 32, blueOuter, blueInner);

        // Brushed brass hex nut beside the boss
        const tiny3d::Material brass{{232, 180, 64}, 0.72f, 48.0f, 1.00f, tiny3d::SurfacePattern::Brushed, 1.80f, 0.12f};
        r.DrawHexPrism(1.25f, -0.55f, 0.55f, 1.05f, 0.48f, brass, true);

        // Circular milling toolpath ring around the outside of the boss + orbiting endmill at constant Z
        const float pathRadius = 1.12f;
        const float pathZ = 1.15f;
        r.DrawRing3D(-0.50f, 0.0f, pathZ, pathRadius, 36, tiny3d::PackARGB(255, 80, 220, 140), 2);

        const float toolAngle = -2.0f * kPi * t;
        const float tx = -0.50f + pathRadius * std::cos(toolAngle);
        const float ty = pathRadius * std::sin(toolAngle);
        const tiny3d::Material shankMat{{216, 224, 234}, 0.88f, 64.0f, 1.25f};
        const tiny3d::Material fluteMat{{232, 88, 72}, 0.50f, 36.0f, 0.80f};
        r.DrawCylinder(tx, ty, pathZ + 0.55f, pathZ + 1.45f, 0.14f, 18, shankMat, true, true);
        r.DrawCylinder(tx, ty, pathZ, pathZ + 0.55f, 0.11f, 18, fluteMat, true, true);

        // XYZ coordinate triad arrows at corner
        const tiny3d::Vec3 origin{-2.7f, -2.3f, 0.05f};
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
    renderer.SetShading(tiny3d::Shading::Phong);

    for (int i = 0; i < frames; ++i)
    {
        const float t = (frames == 1) ? 0.0f : (static_cast<float>(i) / static_cast<float>(frames));
        RenderScene(renderer, fb, kW, kH, t);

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
