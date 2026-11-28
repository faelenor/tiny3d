#include "tiny3d/Renderer.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
    int g_passed = 0;
    int g_failed = 0;

    void Check(const char* name, bool ok)
    {
        if (ok)
        {
            ++g_passed;
            std::printf("  ok   %s\n", name);
        }
        else
        {
            ++g_failed;
            std::printf("  FAIL %s\n", name);
        }
    }

    size_t CountOpaquePixels(const std::vector<uint32_t>& buf)
    {
        size_t n = 0;
        for (uint32_t px : buf)
        {
            if ((px >> 24) != 0u) ++n;
        }
        return n;
    }
}

int main()
{
    constexpr int W = 128;
    constexpr int H = 128;
    std::vector<uint32_t> buf(W * H, 0u);
    tiny3d::Renderer r;
    tiny3d::Camera cam;
    cam.position = {0.0f, -6.0f, 0.0f};
    cam.target = {0.0f, 0.0f, 0.0f};
    cam.fovYDeg = 45.0f;

    r.BeginFrame(buf.data(), W, H, W * 4, cam, 0u);

    float sx = 0.0f, sy = 0.0f, depth = 0.0f;
    const bool okOrigin = r.Project({0.0f, 0.0f, 0.0f}, sx, sy, depth);
    Check("Project maps origin to center of viewport",
          okOrigin && std::fabs(sx - W * 0.5f) < 0.5f && std::fabs(sy - H * 0.5f) < 0.5f && depth > 5.0f);

    Check("Project rejects points behind camera",
          !r.Project({0.0f, -10.0f, 0.0f}, sx, sy, depth));

    // Z-buffer occlusion: draw red closer than blue, then blue behind red.
    tiny3d::Material redMat{{220, 30, 30}, 0.0f, 8.0f, 0.0f};
    tiny3d::Material blueMat{{30, 30, 220}, 0.0f, 8.0f, 0.0f};
    r.DrawTriangleFlat({-1.0f, 0.0f, -1.0f}, {1.0f, 0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, -1.0f, 0.0f}, redMat);
    r.DrawTriangleFlat({-1.5f, 1.0f, -1.5f}, {1.5f, 1.0f, -1.5f}, {0.0f, 1.0f, 1.5f}, {0.0f, -1.0f, 0.0f}, blueMat);
    const uint32_t centerPx = buf[(H / 2) * W + (W / 2)];
    const uint8_t cr = static_cast<uint8_t>((centerPx >> 16) & 0xFFu);
    const uint8_t cb = static_cast<uint8_t>(centerPx & 0xFFu);
    Check("Closer triangle occludes farther triangle in Z-buffer", cr > cb * 2);

    // 3D line rasterization.
    r.BeginFrame(buf.data(), W, H, W * 4, cam, 0u);
    r.DrawLine3D({-1.5f, 0.0f, 0.0f}, {1.5f, 0.0f, 0.0f}, 0xFF00FF00u, 2);
    Check("DrawLine3D draws visible pixels across viewport", CountOpaquePixels(buf) > 80);

    // Gouraud shading on a metallic cylinder.
    r.BeginFrame(buf.data(), W, H, W * 4, cam, 0u);
    tiny3d::Material steel{{180, 188, 198}, 0.85f, 48.0f, 0.75f};
    r.DrawCylinder(0.0f, 0.0f, -1.0f, 1.0f, 0.8f, 24, steel, true, true);
    uint8_t minLuma = 255, maxLuma = 0;
    for (uint32_t px : buf)
    {
        if ((px >> 24) == 0u) continue;
        const uint8_t l = static_cast<uint8_t>(((px >> 16) & 0xFFu));
        if (l < minLuma) minLuma = l;
        if (l > maxLuma) maxLuma = l;
    }
    Check("Gouraud cylinder shading creates curved highlight/shadow contrast",
          CountOpaquePixels(buf) > 500 && (maxLuma - minLuma) >= 50);

    // Phong shading on a metallic cylinder.
    r.SetShading(tiny3d::Shading::Phong);
    r.BeginFrame(buf.data(), W, H, W * 4, cam, 0u);
    r.DrawCylinder(0.0f, 0.0f, -1.0f, 1.0f, 0.8f, 24, steel, true, true);
    uint8_t pMinLuma = 255, pMaxLuma = 0;
    for (uint32_t px : buf)
    {
        if ((px >> 24) == 0u) continue;
        const uint8_t l = static_cast<uint8_t>((px >> 16) & 0xFFu);
        if (l < pMinLuma) pMinLuma = l;
        if (l > pMaxLuma) pMaxLuma = l;
    }
    Check("Phong cylinder shading creates curved highlight/shadow contrast",
          CountOpaquePixels(buf) > 500 && (pMaxLuma - pMinLuma) >= 50);

    // Procedural surface patterns produce visible pixel variation on flat faces.
    auto checkPattern = [&](const char* label, tiny3d::SurfacePattern pat) {
        r.BeginFrame(buf.data(), W, H, W * 4, cam, 0u);
        tiny3d::Material m{{180, 140, 100}, 0.25f, 24.0f, 0.30f, pat, 1.5f, 0.25f};
        r.DrawBox({-1.2f, -1.2f, -1.2f}, {1.2f, 1.2f, 1.2f}, m, false);
        uint8_t lo = 255, hi = 0;
        for (uint32_t px : buf)
        {
            if ((px >> 24) == 0u) continue;
            const uint8_t l = static_cast<uint8_t>((px >> 16) & 0xFFu);
            if (l < lo) lo = l;
            if (l > hi) hi = l;
        }
        Check(label, CountOpaquePixels(buf) > 500 && (hi - lo) >= 12);
    };
    checkPattern("Procedural Brushed pattern modulates flat box surface", tiny3d::SurfacePattern::Brushed);
    checkPattern("Procedural Turned pattern modulates flat box surface", tiny3d::SurfacePattern::Turned);
    checkPattern("Procedural Wood pattern modulates flat box surface", tiny3d::SurfacePattern::Wood);

    // Moving world-space LightRig shifts the Phong highlight across a cylinder.
    tiny3d::LightRig rigLeft;
    rigLeft.worldSpace = true;
    rigLeft.keyOffset = {-0.8f, -0.6f, 0.2f};
    rigLeft.keySpecOffset = {-0.8f, -0.6f, 0.0f};
    r.SetLightRig(rigLeft);
    r.BeginFrame(buf.data(), W, H, W * 4, cam, 0u);
    r.DrawCylinder(0.0f, 0.0f, -1.0f, 1.0f, 0.8f, 24, steel, false, false);
    int leftPeakX = 0;
    uint8_t leftPeakV = 0;
    for (int x = 0; x < W; ++x)
    {
        const uint32_t px = buf[(H / 2) * W + x];
        if ((px >> 24) == 0u) continue;
        const uint8_t v = static_cast<uint8_t>((px >> 16) & 0xFFu);
        if (v > leftPeakV) { leftPeakV = v; leftPeakX = x; }
    }

    tiny3d::LightRig rigRight = rigLeft;
    rigRight.keyOffset = {0.8f, -0.6f, 0.2f};
    rigRight.keySpecOffset = {0.8f, -0.6f, 0.0f};
    r.SetLightRig(rigRight);
    r.BeginFrame(buf.data(), W, H, W * 4, cam, 0u);
    r.DrawCylinder(0.0f, 0.0f, -1.0f, 1.0f, 0.8f, 24, steel, false, false);
    int rightPeakX = 0;
    uint8_t rightPeakV = 0;
    for (int x = 0; x < W; ++x)
    {
        const uint32_t px = buf[(H / 2) * W + x];
        if ((px >> 24) == 0u) continue;
        const uint8_t v = static_cast<uint8_t>((px >> 16) & 0xFFu);
        if (v > rightPeakV) { rightPeakV = v; rightPeakX = x; }
    }
    Check("Moving world-space LightRig shifts specular highlight horizontally", rightPeakX > leftPeakX + 8);
    r.SetLightRig(tiny3d::LightRig{});
    r.SetShading(tiny3d::Shading::Gouraud);

    // Zero/negative viewport, vertical camera, and off-screen line clipping.
    tiny3d::Camera vertCam;
    vertCam.position = {0.0f, 0.0f, 10.0f};
    vertCam.target = {0.0f, 0.0f, 0.0f};
    r.BeginFrame(nullptr, 0, -5, 0, vertCam, 0u);
    const bool zeroSafe = (r.Width() == 0 && r.Height() == 0);
    std::vector<uint32_t> vertBuf(64 * 64, 0u);
    r.BeginFrame(vertBuf.data(), 64, 64, 64 * 4, vertCam, 0u);
    r.DrawLine3D({-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0xFFFFFFFFu, 1);
    r.DrawLine3D({-100.0f, -100.0f, 0.0f}, {100.0f, 100.0f, 0.0f}, 0xFF00FF00u, 2);
    Check("Handles zero/negative viewports, vertical camera, and clipped off-screen lines",
          zeroSafe && CountOpaquePixels(vertBuf) > 20);

    std::printf("\n%d check(s), %d failed\n", g_passed + g_failed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
