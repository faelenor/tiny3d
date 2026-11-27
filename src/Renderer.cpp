#include "tiny3d/Renderer.h"

#include <algorithm>
#include <cstring>

namespace tiny3d
{
    namespace
    {
        constexpr float kPi = 3.14159265358979323846f;

        inline float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

        inline uint8_t ToByte(float v)
        {
            const int iv = static_cast<int>(Clamp01(v) * 255.0f + 0.5f);
            return static_cast<uint8_t>(iv < 0 ? 0 : (iv > 255 ? 255 : iv));
        }
    }

    void Renderer::BeginFrame(uint32_t* pixels, int width, int height, int strideBytes,
                              const Camera& cam, uint32_t clearARGB)
    {
        if (width <= 0 || height <= 0 || strideBytes < width * static_cast<int>(sizeof(uint32_t)))
        {
            m_pixels = nullptr;
            m_width = 0;
            m_height = 0;
            m_stridePixels = 0;
            return;
        }

        m_pixels = pixels;
        m_width = width;
        m_height = height;
        m_stridePixels = strideBytes / static_cast<int>(sizeof(uint32_t));
        m_halfW = static_cast<float>(width) * 0.5f;
        m_halfH = static_cast<float>(height) * 0.5f;

        const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
        if (m_zbuf.size() != count)
        {
            m_zbuf.resize(count);
        }
        std::fill(m_zbuf.begin(), m_zbuf.end(), 1e9f);

        if (m_pixels != nullptr)
        {
            for (int y = 0; y < m_height; ++y)
            {
                uint32_t* row = m_pixels + y * m_stridePixels;
                if (clearARGB == 0u)
                {
                    std::memset(row, 0, static_cast<size_t>(m_width) * sizeof(uint32_t));
                }
                else
                {
                    std::fill(row, row + m_width, clearARGB);
                }
            }
        }

        m_camPos = cam.position;
        m_camFwd = Normalize(cam.target - cam.position);
        const Vec3 worldUp = (std::fabs(m_camFwd.z) > 0.999f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f};
        m_camRight = Normalize(Cross(m_camFwd, worldUp));
        m_camUp = Cross(m_camRight, m_camFwd);

        const float tanHalf = std::tan(cam.fovYDeg * 0.5f * kPi / 180.0f);
        m_projScaleY = m_halfH / std::max(tanHalf, 1e-4f);
        m_projScaleX = m_projScaleY;
    }

    bool Renderer::Project(const Vec3& p, float& sx, float& sy, float& depth) const
    {
        const Vec3 d = p - m_camPos;
        depth = Dot(d, m_camFwd);
        if (depth <= 0.1f)
        {
            return false;
        }
        const float invD = 1.0f / depth;
        sx = m_halfW + Dot(d, m_camRight) * invD * m_projScaleX;
        sy = m_halfH - Dot(d, m_camUp) * invD * m_projScaleY;
        return true;
    }

    void Renderer::ShadeVertex(const Vec3& worldPos, const Vec3& normal, const Material& mat,
                               float& outR, float& outG, float& outB) const
    {
        const Vec3 n = Normalize(normal);
        const Vec3 v = Normalize(m_camPos - worldPos);

        // High-contrast 3-point studio lighting so curved metal cylinders & facets pop clearly.
        static const Vec3 kKeyDir = Normalize({-0.58f, -0.45f, 0.72f});
        static const Vec3 kFillDir = Normalize({0.78f, -0.18f, 0.38f});
        static const Vec3 kRimDir = Normalize({0.25f, 0.85f, 0.42f});

        const float ndlKey = std::max(0.0f, Dot(n, kKeyDir));
        const Vec3 hKey = Normalize(kKeyDir + v);
        const float specKey = std::pow(std::max(0.0f, Dot(n, hKey)), mat.shininess) * mat.specular;

        const float ndlFill = std::max(0.0f, Dot(n, kFillDir));
        const float ndlRim = std::max(0.0f, Dot(n, kRimDir));

        // Subtle dark-to-bright metallic reflection wrap on curved surfaces.
        const float fresnel = std::pow(1.0f - std::max(0.0f, Dot(n, v)), 3.0f) * mat.metallic * 0.28f;

        const float br = static_cast<float>(mat.base.r) / 255.0f;
        const float bg = static_cast<float>(mat.base.g) / 255.0f;
        const float bb = static_cast<float>(mat.base.b) / 255.0f;

        const float amb = 0.14f + 0.10f * (0.5f + 0.5f * n.z);
        const float diffFactor = amb + (1.0f - 0.35f * mat.metallic) * (0.82f * ndlKey + 0.24f * ndlFill);

        // Specular tint blends white with base metal color.
        const float sr = 1.0f - mat.metallic * (1.0f - br);
        const float sg = 1.0f - mat.metallic * (1.0f - bg);
        const float sb = 1.0f - mat.metallic * (1.0f - bb);

        const float specTotal = specKey + 0.22f * ndlRim * mat.metallic + fresnel;

        outR = Clamp01(br * diffFactor + sr * specTotal * 1.05f);
        outG = Clamp01(bg * diffFactor + sg * specTotal * 1.02f);
        outB = Clamp01(bb * diffFactor + sb * specTotal * 0.98f);
    }

    void Renderer::PutPixel(int x, int y, float depth, uint32_t argb)
    {
        if (m_pixels == nullptr || x < 0 || x >= m_width || y < 0 || y >= m_height)
        {
            return;
        }
        const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x);
        if (depth < m_zbuf[idx])
        {
            m_zbuf[idx] = depth;
            m_pixels[y * m_stridePixels + x] = argb;
        }
    }

    void Renderer::RasterizeTriangleFlat(const ShadedVert& v0, const ShadedVert& v1, const ShadedVert& v2,
                                         uint32_t argb)
    {
        if (m_pixels == nullptr)
        {
            return;
        }

        const int minX = std::max(0, static_cast<int>(std::floor(std::min({v0.sx, v1.sx, v2.sx}))));
        const int maxX = std::min(m_width - 1, static_cast<int>(std::ceil(std::max({v0.sx, v1.sx, v2.sx}))));
        const int minY = std::max(0, static_cast<int>(std::floor(std::min({v0.sy, v1.sy, v2.sy}))));
        const int maxY = std::min(m_height - 1, static_cast<int>(std::ceil(std::max({v0.sy, v1.sy, v2.sy}))));
        if (minX > maxX || minY > maxY)
        {
            return;
        }

        const float denom = (v1.sy - v2.sy) * (v0.sx - v2.sx) + (v2.sx - v1.sx) * (v0.sy - v2.sy);
        if (std::fabs(denom) < 1e-5f)
        {
            return;
        }
        const float invD = 1.0f / denom;

        const float a0 = (v1.sy - v2.sy) * invD;
        const float b0 = (v2.sx - v1.sx) * invD;
        const float a1 = (v2.sy - v0.sy) * invD;
        const float b1 = (v0.sx - v2.sx) * invD;

        for (int py = minY; py <= maxY; ++py)
        {
            const float cy = static_cast<float>(py) + 0.5f;
            float w0 = a0 * (static_cast<float>(minX) + 0.5f - v2.sx) + b0 * (cy - v2.sy);
            float w1 = a1 * (static_cast<float>(minX) + 0.5f - v2.sx) + b1 * (cy - v2.sy);
            uint32_t* row = m_pixels + py * m_stridePixels;
            float* zrow = m_zbuf.data() + static_cast<size_t>(py) * static_cast<size_t>(m_width);

            for (int px = minX; px <= maxX; ++px, w0 += a0, w1 += a1)
            {
                const float w2 = 1.0f - w0 - w1;
                if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f)
                {
                    continue;
                }
                const float z = w0 * v0.depth + w1 * v1.depth + w2 * v2.depth;
                if (z < zrow[px])
                {
                    zrow[px] = z;
                    row[px] = argb;
                }
            }
        }
    }

    void Renderer::RasterizeTriangleGouraud(const ShadedVert& v0, const ShadedVert& v1, const ShadedVert& v2)
    {
        if (m_pixels == nullptr)
        {
            return;
        }

        const int minX = std::max(0, static_cast<int>(std::floor(std::min({v0.sx, v1.sx, v2.sx}))));
        const int maxX = std::min(m_width - 1, static_cast<int>(std::ceil(std::max({v0.sx, v1.sx, v2.sx}))));
        const int minY = std::max(0, static_cast<int>(std::floor(std::min({v0.sy, v1.sy, v2.sy}))));
        const int maxY = std::min(m_height - 1, static_cast<int>(std::ceil(std::max({v0.sy, v1.sy, v2.sy}))));
        if (minX > maxX || minY > maxY)
        {
            return;
        }

        const float denom = (v1.sy - v2.sy) * (v0.sx - v2.sx) + (v2.sx - v1.sx) * (v0.sy - v2.sy);
        if (std::fabs(denom) < 1e-5f)
        {
            return;
        }
        const float invD = 1.0f / denom;

        const float a0 = (v1.sy - v2.sy) * invD;
        const float b0 = (v2.sx - v1.sx) * invD;
        const float a1 = (v2.sy - v0.sy) * invD;
        const float b1 = (v0.sx - v2.sx) * invD;

        for (int py = minY; py <= maxY; ++py)
        {
            const float cy = static_cast<float>(py) + 0.5f;
            float w0 = a0 * (static_cast<float>(minX) + 0.5f - v2.sx) + b0 * (cy - v2.sy);
            float w1 = a1 * (static_cast<float>(minX) + 0.5f - v2.sx) + b1 * (cy - v2.sy);
            uint32_t* row = m_pixels + py * m_stridePixels;
            float* zrow = m_zbuf.data() + static_cast<size_t>(py) * static_cast<size_t>(m_width);

            for (int px = minX; px <= maxX; ++px, w0 += a0, w1 += a1)
            {
                const float w2 = 1.0f - w0 - w1;
                if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f)
                {
                    continue;
                }
                const float z = w0 * v0.depth + w1 * v1.depth + w2 * v2.depth;
                if (z < zrow[px])
                {
                    zrow[px] = z;
                    const float cr = w0 * v0.r + w1 * v1.r + w2 * v2.r;
                    const float cg = w0 * v0.g + w1 * v1.g + w2 * v2.g;
                    const float cb = w0 * v0.b + w1 * v1.b + w2 * v2.b;
                    row[px] = PackARGB(255, ToByte(cr), ToByte(cg), ToByte(cb));
                }
            }
        }
    }

    void Renderer::DrawTriangleFlat(const Vec3& v0, const Vec3& v1, const Vec3& v2,
                                    const Vec3& normal, const Material& mat)
    {
        const Vec3 center = (v0 + v1 + v2) * (1.0f / 3.0f);
        if (Dot(normal, m_camPos - center) <= -0.02f)
        {
            return;
        }

        ShadedVert sv0, sv1, sv2;
        if (!Project(v0, sv0.sx, sv0.sy, sv0.depth) ||
            !Project(v1, sv1.sx, sv1.sy, sv1.depth) ||
            !Project(v2, sv2.sx, sv2.sy, sv2.depth))
        {
            return;
        }

        float r = 0.0f, g = 0.0f, b = 0.0f;
        ShadeVertex(center, normal, mat, r, g, b);
        RasterizeTriangleFlat(sv0, sv1, sv2, PackARGB(255, ToByte(r), ToByte(g), ToByte(b)));
    }

    void Renderer::DrawTriangleGouraud(const Vec3& v0, const Vec3& n0,
                                       const Vec3& v1, const Vec3& n1,
                                       const Vec3& v2, const Vec3& n2,
                                       const Material& mat)
    {
        const Vec3 faceN = Cross(v1 - v0, v2 - v0);
        const Vec3 center = (v0 + v1 + v2) * (1.0f / 3.0f);
        if (Dot(faceN, m_camPos - center) <= -0.05f && Dot(n0 + n1 + n2, m_camPos - center) <= -0.05f)
        {
            return;
        }

        ShadedVert sv0, sv1, sv2;
        if (!Project(v0, sv0.sx, sv0.sy, sv0.depth) ||
            !Project(v1, sv1.sx, sv1.sy, sv1.depth) ||
            !Project(v2, sv2.sx, sv2.sy, sv2.depth))
        {
            return;
        }

        ShadeVertex(v0, n0, mat, sv0.r, sv0.g, sv0.b);
        ShadeVertex(v1, n1, mat, sv1.r, sv1.g, sv1.b);
        ShadeVertex(v2, n2, mat, sv2.r, sv2.g, sv2.b);
        RasterizeTriangleGouraud(sv0, sv1, sv2);
    }

    void Renderer::DrawBox(const Vec3& a, const Vec3& b, const Material& mat,
                           bool drawEdges, uint32_t edgeARGB)
    {
        const float x0 = a.x, y0 = a.y, z0 = a.z;
        const float x1 = b.x, y1 = b.y, z1 = b.z;

        auto quad = [&](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, const Vec3& n)
        {
            const Vec3 center = (p0 + p2) * 0.5f;
            if (Dot(n, m_camPos - center) <= -0.02f)
            {
                return;
            }
            DrawTriangleFlat(p0, p1, p2, n, mat);
            DrawTriangleFlat(p0, p2, p3, n, mat);
            if (drawEdges)
            {
                DrawLine3D(p0, p1, edgeARGB, 1, -0.03f);
                DrawLine3D(p1, p2, edgeARGB, 1, -0.03f);
                DrawLine3D(p2, p3, edgeARGB, 1, -0.03f);
                DrawLine3D(p3, p0, edgeARGB, 1, -0.03f);
            }
        };

        quad({x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}, {0, 0, 1});
        quad({x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, {x0, y0, z0}, {0, 0, -1});
        quad({x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}, {0, -1, 0});
        quad({x1, y1, z0}, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {0, 1, 0});
        quad({x0, y1, z0}, {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {-1, 0, 0});
        quad({x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}, {1, 0, 0});
    }

    void Renderer::DrawCylinder(float cx, float cy, float z0, float z1, float radius,
                                int segs, const Material& mat, bool topCap, bool bottomCap)
    {
        for (int i = 0; i < segs; ++i)
        {
            const float a0 = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(segs);
            const float a1 = 2.0f * kPi * static_cast<float>((i + 1) % segs) / static_cast<float>(segs);
            const Vec3 n0{std::cos(a0), std::sin(a0), 0.0f};
            const Vec3 n1{std::cos(a1), std::sin(a1), 0.0f};

            const Vec3 p0{cx + radius * n0.x, cy + radius * n0.y, z0};
            const Vec3 p1{cx + radius * n1.x, cy + radius * n1.y, z0};
            const Vec3 p2{cx + radius * n1.x, cy + radius * n1.y, z1};
            const Vec3 p3{cx + radius * n0.x, cy + radius * n0.y, z1};

            DrawTriangleGouraud(p0, n0, p1, n1, p2, n1, mat);
            DrawTriangleGouraud(p0, n0, p2, n1, p3, n0, mat);

            if (topCap)
            {
                DrawTriangleFlat({cx, cy, z1}, p3, p2, {0, 0, 1}, mat);
            }
            if (bottomCap)
            {
                DrawTriangleFlat({cx, cy, z0}, p1, p0, {0, 0, -1}, mat);
            }
        }
    }

    void Renderer::DrawHollowCylinder(float cx, float cy, float z0, float z1, float zFloor,
                                      float rOut, float rIn, int segs,
                                      const Material& outerMat, const Material& innerMat)
    {
        DrawCylinder(cx, cy, z0, z1, rOut, segs, outerMat, false, false);

        for (int i = 0; i < segs; ++i)
        {
            const float a0 = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(segs);
            const float a1 = 2.0f * kPi * static_cast<float>((i + 1) % segs) / static_cast<float>(segs);
            const float c0 = std::cos(a0), s0 = std::sin(a0);
            const float c1 = std::cos(a1), s1 = std::sin(a1);

            // Inner bore wall (inward-pointing normals for realistic concave lighting).
            const Vec3 ni0{-c0, -s0, 0.0f};
            const Vec3 ni1{-c1, -s1, 0.0f};
            const Vec3 ib0{cx + rIn * c0, cy + rIn * s0, zFloor};
            const Vec3 ib1{cx + rIn * c1, cy + rIn * s1, zFloor};
            const Vec3 it1{cx + rIn * c1, cy + rIn * s1, z1};
            const Vec3 it0{cx + rIn * c0, cy + rIn * s0, z1};
            DrawTriangleGouraud(ib1, ni1, ib0, ni0, it0, ni0, innerMat);
            DrawTriangleGouraud(ib1, ni1, it0, ni0, it1, ni1, innerMat);

            // Bore floor.
            DrawTriangleFlat({cx, cy, zFloor}, ib0, ib1, {0, 0, 1}, innerMat);

            // Top annular ring.
            const Vec3 ot0{cx + rOut * c0, cy + rOut * s0, z1};
            const Vec3 ot1{cx + rOut * c1, cy + rOut * s1, z1};
            DrawTriangleFlat(ot0, ot1, it1, {0, 0, 1}, outerMat);
            DrawTriangleFlat(ot0, it1, it0, {0, 0, 1}, outerMat);

            // Crisp inner bore lip line.
            DrawLine3D(it0, it1, 0xFF141C26u, 1, -0.04f);
        }
    }

    void Renderer::DrawHexPrism(float cx, float cy, float z0, float z1, float radius,
                                const Material& mat, bool topCap)
    {
        constexpr int kSides = 6;
        for (int i = 0; i < kSides; ++i)
        {
            const float a0 = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(kSides);
            const float a1 = 2.0f * kPi * static_cast<float>((i + 1) % kSides) / static_cast<float>(kSides);
            const float am = 2.0f * kPi * (static_cast<float>(i) + 0.5f) / static_cast<float>(kSides);

            const Vec3 n{std::cos(am), std::sin(am), 0.0f};
            const Vec3 p0{cx + radius * std::cos(a0), cy + radius * std::sin(a0), z0};
            const Vec3 p1{cx + radius * std::cos(a1), cy + radius * std::sin(a1), z0};
            const Vec3 p2{cx + radius * std::cos(a1), cy + radius * std::sin(a1), z1};
            const Vec3 p3{cx + radius * std::cos(a0), cy + radius * std::sin(a0), z1};

            DrawTriangleFlat(p0, p1, p2, n, mat);
            DrawTriangleFlat(p0, p2, p3, n, mat);
            if (topCap)
            {
                DrawTriangleFlat({cx, cy, z1}, p3, p2, {0, 0, 1}, mat);
            }
        }
    }

    void Renderer::DrawLine3D(const Vec3& a, const Vec3& b, uint32_t argb,
                              int thickness, float zBias)
    {
        float x0 = 0.0f, y0 = 0.0f, z0 = 0.0f;
        float x1 = 0.0f, y1 = 0.0f, z1 = 0.0f;
        if (!Project(a, x0, y0, z0) || !Project(b, x1, y1, z1))
        {
            return;
        }

        const float dx = x1 - x0;
        const float dy = y1 - y0;
        const int r = thickness / 2;

        // Liang-Barsky 2D viewport clipping so zoomed-in lines never step thousands of off-screen pixels.
        const float minX = static_cast<float>(-r);
        const float maxX = static_cast<float>(m_width - 1 + r);
        const float minY = static_cast<float>(-r);
        const float maxY = static_cast<float>(m_height - 1 + r);
        float t0 = 0.0f;
        float t1 = 1.0f;
        auto clipEdge = [&](float p, float q) -> bool
        {
            if (p == 0.0f) return q >= 0.0f;
            const float u = q / p;
            if (p < 0.0f) { if (u > t1) return false; if (u > t0) t0 = u; }
            else          { if (u < t0) return false; if (u < t1) t1 = u; }
            return true;
        };
        if (!clipEdge(-dx, x0 - minX) || !clipEdge(dx, maxX - x0) ||
            !clipEdge(-dy, y0 - minY) || !clipEdge(dy, maxY - y0))
        {
            return;
        }

        const float cx0 = x0 + dx * t0;
        const float cy0 = y0 + dy * t0;
        const float cz0 = z0 + (z1 - z0) * t0;
        const float cdx = dx * (t1 - t0);
        const float cdy = dy * (t1 - t0);
        const float cdz = (z1 - z0) * (t1 - t0);

        const int steps = std::max(1, static_cast<int>(std::max(std::fabs(cdx), std::fabs(cdy)) * 1.4f));

        for (int i = 0; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const int px = static_cast<int>(cx0 + cdx * t + 0.5f);
            const int py = static_cast<int>(cy0 + cdy * t + 0.5f);
            const float pz = cz0 + cdz * t + zBias;

            if (r == 0)
            {
                PutPixel(px, py, pz, argb);
            }
            else
            {
                for (int oy = -r; oy <= r; ++oy)
                {
                    for (int ox = -r; ox <= r; ++ox)
                    {
                        PutPixel(px + ox, py + oy, pz, argb);
                    }
                }
            }
        }
    }

    void Renderer::DrawRing3D(float cx, float cy, float z, float radius,
                              int segs, uint32_t argb, int thickness)
    {
        for (int i = 0; i < segs; ++i)
        {
            const float a0 = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(segs);
            const float a1 = 2.0f * kPi * static_cast<float>((i + 1) % segs) / static_cast<float>(segs);
            DrawLine3D({cx + radius * std::cos(a0), cy + radius * std::sin(a0), z},
                       {cx + radius * std::cos(a1), cy + radius * std::sin(a1), z},
                       argb, thickness, -0.12f);
        }
    }

    void Renderer::DrawArrow3D(const Vec3& a, const Vec3& b, uint32_t argb)
    {
        DrawLine3D(a, b, argb, 2, -0.15f);

        float x0 = 0.0f, y0 = 0.0f, z0 = 0.0f;
        float x1 = 0.0f, y1 = 0.0f, z1 = 0.0f;
        if (!Project(a, x0, y0, z0) || !Project(b, x1, y1, z1))
        {
            return;
        }
        const float dx = x1 - x0;
        const float dy = y1 - y0;
        const float len = std::hypot(dx, dy);
        if (len < 3.0f)
        {
            return;
        }
        const float ux = dx / len;
        const float uy = dy / len;
        const float px = -uy;
        const float py = ux;
        constexpr float kHead = 7.5f;

        for (float side : {-1.0f, 1.0f})
        {
            const float hx = x1 - ux * kHead + px * kHead * 0.65f * side;
            const float hy = y1 - uy * kHead + py * kHead * 0.65f * side;
            const int steps = static_cast<int>(kHead * 1.6f);
            for (int k = 0; k <= steps; ++k)
            {
                const float t = static_cast<float>(k) / static_cast<float>(steps);
                const int ix = static_cast<int>(x1 + (hx - x1) * t + 0.5f);
                const int iy = static_cast<int>(y1 + (hy - y1) * t + 0.5f);
                PutPixel(ix, iy, z1 - 0.18f, argb);
                PutPixel(ix + 1, iy, z1 - 0.18f, argb);
            }
        }
    }
}
