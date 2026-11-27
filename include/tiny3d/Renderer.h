#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

// Lightweight, dependency-free Z-buffered 3D software renderer for embedded devices.
// Renders flat/Gouraud/Blinn-Phong-shaded triangles, primitives, and clipped 3D lines directly
// into caller-supplied ARGB8888 pixel buffers (e.g. LVGL canvases or framebuffers).
namespace tiny3d
{
    struct Vec3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;

        Vec3 operator+(const Vec3& b) const { return {x + b.x, y + b.y, z + b.z}; }
        Vec3 operator-(const Vec3& b) const { return {x - b.x, y - b.y, z - b.z}; }
        Vec3 operator-() const { return {-x, -y, -z}; }
        Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    };

    inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    inline Vec3 Cross(const Vec3& a, const Vec3& b)
    {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }

    inline float Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }

    inline Vec3 Normalize(const Vec3& a)
    {
        const float len = Length(a);
        return len > 1e-6f ? a * (1.0f / len) : Vec3{0.0f, 0.0f, 1.0f};
    }

    struct ColorRGB
    {
        uint8_t r = 255;
        uint8_t g = 255;
        uint8_t b = 255;
    };

    inline uint32_t PackARGB(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
    {
        return (static_cast<uint32_t>(a) << 24) |
               (static_cast<uint32_t>(r) << 16) |
               (static_cast<uint32_t>(g) << 8) |
               static_cast<uint32_t>(b);
    }

    struct Material
    {
        ColorRGB base{180, 180, 180};
        float metallic = 0.25f;
        float shininess = 24.0f;
        float specular = 0.45f;
    };

    struct Camera
    {
        Vec3 position{-5.8f, -7.2f, 6.4f};
        Vec3 target{0.0f, 0.0f, 1.0f};
        float fovYDeg = 27.0f;
    };

    enum class Shading
    {
        Gouraud,
        Phong,
    };

    class Renderer
    {
    public:
        void SetShading(Shading mode) { m_shading = mode; }
        [[nodiscard]] Shading GetShading() const { return m_shading; }

        void BeginFrame(uint32_t* pixels, int width, int height, int strideBytes,
                        const Camera& cam, uint32_t clearARGB = 0x00000000u);

        bool Project(const Vec3& p, float& sx, float& sy, float& depth) const;

        void DrawTriangleFlat(const Vec3& v0, const Vec3& v1, const Vec3& v2,
                              const Vec3& normal, const Material& mat);

        void DrawTriangleGouraud(const Vec3& v0, const Vec3& n0,
                                 const Vec3& v1, const Vec3& n1,
                                 const Vec3& v2, const Vec3& n2,
                                 const Material& mat);

        void DrawTrianglePhong(const Vec3& v0, const Vec3& n0,
                               const Vec3& v1, const Vec3& n1,
                               const Vec3& v2, const Vec3& n2,
                               const Material& mat);

        void DrawBox(const Vec3& minPt, const Vec3& maxPt, const Material& mat,
                     bool drawEdges = true, uint32_t edgeARGB = 0xFF161E28u);

        void DrawCylinder(float cx, float cy, float z0, float z1, float radius,
                          int segs, const Material& mat, bool topCap = true, bool bottomCap = false);

        void DrawHollowCylinder(float cx, float cy, float z0, float z1, float zFloor,
                                float rOut, float rIn, int segs,
                                const Material& outerMat, const Material& innerMat);

        void DrawHexPrism(float cx, float cy, float z0, float z1, float radius,
                          const Material& mat, bool topCap = true);

        void DrawLine3D(const Vec3& a, const Vec3& b, uint32_t argb,
                        int thickness = 1, float zBias = -0.05f);

        void DrawRing3D(float cx, float cy, float z, float radius,
                        int segs, uint32_t argb, int thickness = 2);

        void DrawArrow3D(const Vec3& a, const Vec3& b, uint32_t argb);

        [[nodiscard]] int Width() const { return m_width; }
        [[nodiscard]] int Height() const { return m_height; }

    private:
        struct ShadedVert
        {
            float sx = 0.0f;
            float sy = 0.0f;
            float depth = 0.0f;
            float r = 0.0f;
            float g = 0.0f;
            float b = 0.0f;
        };

        struct PhongVert
        {
            float sx = 0.0f;
            float sy = 0.0f;
            float depth = 0.0f;
            float nx = 0.0f;
            float ny = 0.0f;
            float nz = 0.0f;
        };

        void ShadeVertex(const Vec3& worldPos, const Vec3& normal, const Material& mat,
                         float& outR, float& outG, float& outB) const;
        void RasterizeTriangleFlat(const ShadedVert& v0, const ShadedVert& v1, const ShadedVert& v2,
                                   uint32_t argb);
        void RasterizeTriangleGouraud(const ShadedVert& v0, const ShadedVert& v1, const ShadedVert& v2);
        void RasterizeTrianglePhong(const PhongVert& v0, const PhongVert& v1, const PhongVert& v2,
                                    const Material& mat);
        void PutPixel(int x, int y, float depth, uint32_t argb);
        void PutPixelU16(int x, int y, uint16_t z16, uint32_t argb);

        Shading m_shading = Shading::Gouraud;
        uint32_t* m_pixels = nullptr;
        int m_width = 0;
        int m_height = 0;
        int m_stridePixels = 0;
        std::vector<uint16_t> m_zbuf;

        Vec3 m_camPos{};
        Vec3 m_camFwd{};
        Vec3 m_camRight{};
        Vec3 m_camUp{};
        Vec3 m_viewDir{};
        Vec3 m_keyDir{};
        Vec3 m_fillDir{};
        Vec3 m_hKey{};
        int32_t m_keyXQ14 = 0, m_keyYQ14 = 0, m_keyZQ14 = 0;
        int32_t m_fillXQ14 = 0, m_fillYQ14 = 0, m_fillZQ14 = 0;
        int32_t m_hKeyXQ14 = 0, m_hKeyYQ14 = 0, m_hKeyZQ14 = 0;
        int32_t m_viewXQ14 = 0, m_viewYQ14 = 0, m_viewZQ14 = 0;
        float m_projScaleX = 1.0f;
        float m_projScaleY = 1.0f;
        float m_halfW = 0.0f;
        float m_halfH = 0.0f;
    };
}
