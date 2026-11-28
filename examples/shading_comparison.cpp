// Renders a side-by-side 3-panel comparison with a sweeping key light:
//   Left:   Gouraud shading on 10-segment cylinders (highlight pulses/jumps across vertices)
//   Middle: Blinn-Phong shading on the same 10-segment cylinders (smooth gliding highlight)
//   Right:  Blinn-Phong shading + procedural Wood/Turned/Brushed textures
// Usage:
//   ./tiny3d_shading_comparison              # writes compare_00.ppm
//   ./tiny3d_shading_comparison 48 out_dir   # writes 48 frames for animated GIF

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

    void RenderPanel(tiny3d::Renderer& r, uint32_t* dst, int panelW, int panelH, int fullStrideBytes,
                     tiny3d::Shading shading, const tiny3d::LightRig& rig, bool useTextures)
    {
        tiny3d::Camera cam;
        cam.position = {-5.4f, -6.6f, 5.2f};
        cam.target   = {0.0f, 0.0f, 0.72f};
        cam.fovYDeg  = 29.0f;

        r.SetShading(shading);
        r.SetLightRig(rig);
        r.BeginFrame(dst, panelW, panelH, fullStrideBytes, cam, tiny3d::PackARGB(255, 16, 22, 30));

        tiny3d::Material base{{148, 164, 184}, 0.55f, 20.0f, 0.65f};
        tiny3d::Material boreOut{{52, 128, 218}, 0.72f, 64.0f, 1.45f};
        tiny3d::Material boreIn{{28, 76, 144}, 0.62f, 48.0f, 1.00f};
        tiny3d::Material brass{{248, 190, 52}, 0.86f, 64.0f, 1.55f};

        if (useTextures)
        {
            base = {{176, 120, 72}, 0.12f, 16.0f, 0.28f, tiny3d::SurfacePattern::Wood, 1.25f, 0.24f};
            boreOut.pattern = tiny3d::SurfacePattern::Turned;  boreOut.patternScale = 1.80f; boreOut.patternStrength = 0.11f;
            boreIn.pattern  = tiny3d::SurfacePattern::Turned;  boreIn.patternScale  = 1.80f; boreIn.patternStrength  = 0.10f;
            brass.pattern   = tiny3d::SurfacePattern::Brushed; brass.patternScale   = 1.80f; brass.patternStrength   = 0.12f;
        }

        // Medium-low-poly cylinders (16 / 14 segments) make Gouraud's vertex-interpolated highlight
        // pulsing vs. Blinn-Phong's smooth per-pixel gliding highlight clearly visible as the light moves.
        r.DrawBox({-1.65f, -1.45f, 0.0f}, {1.65f, 1.45f, 0.45f}, base, true, tiny3d::PackARGB(255, 28, 22, 16));
        r.DrawHollowCylinder(-0.35f, 0.10f, 0.45f, 1.35f, 0.55f, 0.75f, 0.42f, 16, boreOut, boreIn);
        r.DrawCylinder(0.85f, -0.50f, 0.45f, 1.25f, 0.36f, 14, brass, true, false);
    }
}

int main(int argc, char** argv)
{
    const int frames = (argc > 1) ? std::max(1, std::atoi(argv[1])) : 1;
    const std::string outDir = (argc > 2) ? argv[2] : ".";

    constexpr int kPanelW = 220;
    constexpr int kPanelH = 200;
    constexpr int kGap = 2;
    constexpr int kFullW = kPanelW * 3 + kGap * 2;
    constexpr int kFullH = kPanelH;
    const int strideBytes = kFullW * 4;

    std::vector<uint32_t> fb(static_cast<size_t>(kFullW) * kFullH, tiny3d::PackARGB(255, 42, 54, 70));
    tiny3d::Renderer r;

    for (int i = 0; i < frames; ++i)
    {
        const float t = (frames == 1) ? 0.25f : (static_cast<float>(i) / static_cast<float>(frames));
        // Sweep key light along a wide horizontal ellipse with gentler vertical elevation change
        const float sweepX = std::sin(2.0f * kPi * t) * 0.82f;
        const float sweepZ = std::cos(2.0f * kPi * t);

        tiny3d::LightRig rig;
        rig.keyOffset         = {0.74f, sweepX, 0.48f + 0.22f * sweepZ};
        rig.keySpecOffset     = {0.82f, sweepX, 0.02f + 0.14f * sweepZ};
        rig.fillOffset        = {0.24f, -sweepX, 0.36f - 0.10f * sweepZ};
        rig.keyIntensity      = 0.94f;
        rig.fillIntensity     = 0.28f;
        rig.fillSpecIntensity = 0.22f;

        RenderPanel(r, fb.data(), kPanelW, kPanelH, strideBytes, tiny3d::Shading::Gouraud, rig, false);
        RenderPanel(r, fb.data() + (kPanelW + kGap), kPanelW, kPanelH, strideBytes, tiny3d::Shading::Phong, rig, false);
        RenderPanel(r, fb.data() + 2 * (kPanelW + kGap), kPanelW, kPanelH, strideBytes, tiny3d::Shading::Phong, rig, true);

        char path[256];
        std::snprintf(path, sizeof(path), "%s/compare_%02d.ppm", outDir.c_str(), i);
        if (!WritePpm(path, fb.data(), kFullW, kFullH))
        {
            std::fprintf(stderr, "Failed to write %s\n", path);
            return 1;
        }
    }

    std::printf("Rendered %d frame(s) (%dx%d) into %s\n", frames, kFullW, kFullH, outDir.c_str());
    return 0;
}
