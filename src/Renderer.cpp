#include "tiny3d/Renderer.h"

#include <algorithm>
#include <cstring>

namespace tiny3d
{
    namespace
    {
        constexpr float kPi = 3.14159265358979323846f;
        // Inverted shifted-hyperbolic 16-bit depth: depth in [0, inf) -> [65535, 0] (larger = closer).
        // Clear value is 0 (fast memset), with ~40 ULPs per 0.03 zBias at typical depth 10 and no far clipping.
        constexpr float kZOffset = 4.0f;
        constexpr float kZMax = 65535.0f;
        constexpr int kZShift = 14;
        constexpr float kZFxScale = static_cast<float>(1 << kZShift);
        constexpr int32_t kZFxHalf = 1 << (kZShift - 1);

        inline float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

        inline uint8_t ToByte(float v)
        {
            const int iv = static_cast<int>(Clamp01(v) * 255.0f + 0.5f);
            return static_cast<uint8_t>(iv < 0 ? 0 : (iv > 255 ? 255 : iv));
        }

        inline float DepthToZNorm(float depth)
        {
            const float d = depth > 0.0f ? depth : 0.0f;
            return kZMax * (kZOffset / (d + kZOffset));
        }

        inline uint16_t DepthToU16(float depth)
        {
            const int v = static_cast<int>(DepthToZNorm(depth) + 0.5f);
            return static_cast<uint16_t>(v <= 0 ? 0 : (v >= 65535 ? 65535 : v));
        }

        inline bool ClipSpanEdge(float wBase, float a, float invA, float& lo, float& hi)
        {
            constexpr float kEps = -1e-4f;
            if (a > 1e-8f)
            {
                const float x = (kEps - wBase) * invA;
                if (x > lo) lo = x;
            }
            else if (a < -1e-8f)
            {
                const float x = (kEps - wBase) * invA;
                if (x < hi) hi = x;
            }
            else if (wBase < kEps)
            {
                return false;
            }
            return lo <= hi;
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
        std::memset(m_zbuf.data(), 0, count * sizeof(uint16_t));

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

    void Renderer::PutPixelU16(int x, int y, uint16_t z16, uint32_t argb)
    {
        if (m_pixels == nullptr || static_cast<unsigned>(x) >= static_cast<unsigned>(m_width) ||
            static_cast<unsigned>(y) >= static_cast<unsigned>(m_height))
        {
            return;
        }
        const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x);
        if (z16 > m_zbuf[idx])
        {
            m_zbuf[idx] = z16;
            m_pixels[y * m_stridePixels + x] = argb;
        }
    }

    void Renderer::PutPixel(int x, int y, float depth, uint32_t argb)
    {
        PutPixelU16(x, y, DepthToU16(depth), argb);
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
        const float a2 = -(a0 + a1);

        const float invA0 = (std::fabs(a0) > 1e-8f) ? (1.0f / a0) : 0.0f;
        const float invA1 = (std::fabs(a1) > 1e-8f) ? (1.0f / a1) : 0.0f;
        const float invA2 = (std::fabs(a2) > 1e-8f) ? (1.0f / a2) : 0.0f;

        const float z0 = DepthToZNorm(v0.depth);
        const float z1 = DepthToZNorm(v1.depth);
        const float z2 = DepthToZNorm(v2.depth);
        const float dzdx = a0 * z0 + a1 * z1 + a2 * z2;
        const int32_t dzdxFx = static_cast<int32_t>(std::lround(dzdx * kZFxScale));

        const float maxDx = static_cast<float>(maxX - minX);
        const float startX = static_cast<float>(minX) + 0.5f - v2.sx;

        for (int py = minY; py <= maxY; ++py)
        {
            const float cy = static_cast<float>(py) + 0.5f - v2.sy;
            const float w0Base = a0 * startX + b0 * cy;
            const float w1Base = a1 * startX + b1 * cy;
            const float w2Base = 1.0f - w0Base - w1Base;

            float lo = 0.0f;
            float hi = maxDx;
            if (!ClipSpanEdge(w0Base, a0, invA0, lo, hi) ||
                !ClipSpanEdge(w1Base, a1, invA1, lo, hi) ||
                !ClipSpanEdge(w2Base, a2, invA2, lo, hi))
            {
                continue;
            }

            const int dxL = static_cast<int>(std::ceil(lo));
            const int dxR = static_cast<int>(std::floor(hi));
            if (dxL > dxR)
            {
                continue;
            }

            const int spanL = minX + dxL;
            const int spanR = minX + dxR;
            const float fDxL = static_cast<float>(dxL);
            const float w0L = w0Base + a0 * fDxL;
            const float w1L = w1Base + a1 * fDxL;
            const float w2L = 1.0f - w0L - w1L;

            const float zL = w0L * z0 + w1L * z1 + w2L * z2;
            int32_t zFx = static_cast<int32_t>(zL * kZFxScale) + kZFxHalf;

            uint32_t* row = m_pixels + py * m_stridePixels;
            uint16_t* zrow = m_zbuf.data() + static_cast<size_t>(py) * static_cast<size_t>(m_width);

            for (int px = spanL; px <= spanR; ++px, zFx += dzdxFx)
            {
                const int32_t zVal = zFx >> kZShift;
                if (zVal > static_cast<int32_t>(zrow[px]))
                {
                    zrow[px] = static_cast<uint16_t>(zVal > 65535 ? 65535 : zVal);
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
        const float a2 = -(a0 + a1);

        const float invA0 = (std::fabs(a0) > 1e-8f) ? (1.0f / a0) : 0.0f;
        const float invA1 = (std::fabs(a1) > 1e-8f) ? (1.0f / a1) : 0.0f;
        const float invA2 = (std::fabs(a2) > 1e-8f) ? (1.0f / a2) : 0.0f;

        const float z0 = DepthToZNorm(v0.depth);
        const float z1 = DepthToZNorm(v1.depth);
        const float z2 = DepthToZNorm(v2.depth);
        const int32_t dzdxFx = static_cast<int32_t>(std::lround((a0 * z0 + a1 * z1 + a2 * z2) * kZFxScale));

        // Color channels in Q16.16 over [0, 255]: integer byte sits in bits [23:16].
        constexpr float kColScale = 255.0f * 65536.0f;
        const float r0 = v0.r * kColScale, r1 = v1.r * kColScale, r2 = v2.r * kColScale;
        const float g0 = v0.g * kColScale, g1 = v1.g * kColScale, g2 = v2.g * kColScale;
        const float b0c = v0.b * kColScale, b1c = v1.b * kColScale, b2c = v2.b * kColScale;

        const int32_t drdxFx = static_cast<int32_t>(std::lround(a0 * r0 + a1 * r1 + a2 * r2));
        const int32_t dgdxFx = static_cast<int32_t>(std::lround(a0 * g0 + a1 * g1 + a2 * g2));
        const int32_t dbdxFx = static_cast<int32_t>(std::lround(a0 * b0c + a1 * b1c + a2 * b2c));

        const float maxDx = static_cast<float>(maxX - minX);
        const float startX = static_cast<float>(minX) + 0.5f - v2.sx;

        for (int py = minY; py <= maxY; ++py)
        {
            const float cy = static_cast<float>(py) + 0.5f - v2.sy;
            const float w0Base = a0 * startX + b0 * cy;
            const float w1Base = a1 * startX + b1 * cy;
            const float w2Base = 1.0f - w0Base - w1Base;

            float lo = 0.0f;
            float hi = maxDx;
            if (!ClipSpanEdge(w0Base, a0, invA0, lo, hi) ||
                !ClipSpanEdge(w1Base, a1, invA1, lo, hi) ||
                !ClipSpanEdge(w2Base, a2, invA2, lo, hi))
            {
                continue;
            }

            const int dxL = static_cast<int>(std::ceil(lo));
            const int dxR = static_cast<int>(std::floor(hi));
            if (dxL > dxR)
            {
                continue;
            }

            const int spanL = minX + dxL;
            const int spanR = minX + dxR;
            const float fDxL = static_cast<float>(dxL);
            const float w0L = w0Base + a0 * fDxL;
            const float w1L = w1Base + a1 * fDxL;
            const float w2L = 1.0f - w0L - w1L;

            int32_t zFx = static_cast<int32_t>((w0L * z0 + w1L * z1 + w2L * z2) * kZFxScale) + kZFxHalf;
            int32_t rFx = static_cast<int32_t>(w0L * r0 + w1L * r1 + w2L * r2) + 0x8000;
            int32_t gFx = static_cast<int32_t>(w0L * g0 + w1L * g1 + w2L * g2) + 0x8000;
            int32_t bFx = static_cast<int32_t>(w0L * b0c + w1L * b1c + w2L * b2c) + 0x8000;

            uint32_t* row = m_pixels + py * m_stridePixels;
            uint16_t* zrow = m_zbuf.data() + static_cast<size_t>(py) * static_cast<size_t>(m_width);

            for (int px = spanL; px <= spanR; ++px, zFx += dzdxFx, rFx += drdxFx, gFx += dgdxFx, bFx += dbdxFx)
            {
                const int32_t zVal = zFx >> kZShift;
                if (zVal > static_cast<int32_t>(zrow[px]))
                {
                    zrow[px] = static_cast<uint16_t>(zVal > 65535 ? 65535 : zVal);
                    const uint32_t rr = static_cast<uint32_t>(rFx) & 0x00FF0000u;
                    const uint32_t gg = (static_cast<uint32_t>(gFx) >> 8) & 0x0000FF00u;
                    const uint32_t bb = (static_cast<uint32_t>(bFx) >> 16) & 0x000000FFu;
                    row[px] = 0xFF000000u | rr | gg | bb;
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

    void Renderer::RasterizeTrianglePhong(const PhongVert& v0, const PhongVert& v1, const PhongVert& v2,
                                          const Vec3& viewDir, const Material& mat)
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
        const float a2 = -(a0 + a1);

        const float invA0 = (std::fabs(a0) > 1e-8f) ? (1.0f / a0) : 0.0f;
        const float invA1 = (std::fabs(a1) > 1e-8f) ? (1.0f / a1) : 0.0f;
        const float invA2 = (std::fabs(a2) > 1e-8f) ? (1.0f / a2) : 0.0f;

        const float z0 = DepthToZNorm(v0.depth);
        const float z1 = DepthToZNorm(v1.depth);
        const float z2 = DepthToZNorm(v2.depth);
        const int32_t dzdxFx = static_cast<int32_t>(std::lround((a0 * z0 + a1 * z1 + a2 * z2) * kZFxScale));

        // Interpolate normals in Q11.20 (shift right by 6 -> Q14 for dot products).
        constexpr float kNScale = static_cast<float>(1 << 20);
        const float nx0 = v0.nx * kNScale, nx1 = v1.nx * kNScale, nx2 = v2.nx * kNScale;
        const float ny0 = v0.ny * kNScale, ny1 = v1.ny * kNScale, ny2 = v2.ny * kNScale;
        const float nz0 = v0.nz * kNScale, nz1 = v1.nz * kNScale, nz2 = v2.nz * kNScale;

        const int32_t dnxdxFx = static_cast<int32_t>(std::lround(a0 * nx0 + a1 * nx1 + a2 * nx2));
        const int32_t dnydxFx = static_cast<int32_t>(std::lround(a0 * ny0 + a1 * ny1 + a2 * ny2));
        const int32_t dnzdxFx = static_cast<int32_t>(std::lround(a0 * nz0 + a1 * nz1 + a2 * nz2));

        // Precompute colored 3-point studio lighting & material terms once per triangle in Q14:
        // warm-white key (upper-front-left), cool sky fill (right), warm rim (back-right).
        static const Vec3 kKeyDir = Normalize({-0.68f, -0.35f, 0.64f});
        static const Vec3 kFillDir = Normalize({0.82f, -0.15f, 0.30f});
        static const Vec3 kRimDir = Normalize({0.35f, 0.88f, 0.32f});
        const Vec3 hKey = Normalize(kKeyDir + viewDir);

        constexpr float kQ14 = 16384.0f;
        const int32_t keyX = static_cast<int32_t>(std::lround(kKeyDir.x * kQ14));
        const int32_t keyY = static_cast<int32_t>(std::lround(kKeyDir.y * kQ14));
        const int32_t keyZ = static_cast<int32_t>(std::lround(kKeyDir.z * kQ14));
        const int32_t fillX = static_cast<int32_t>(std::lround(kFillDir.x * kQ14));
        const int32_t fillY = static_cast<int32_t>(std::lround(kFillDir.y * kQ14));
        const int32_t fillZ = static_cast<int32_t>(std::lround(kFillDir.z * kQ14));
        const int32_t rimX = static_cast<int32_t>(std::lround(kRimDir.x * kQ14));
        const int32_t rimY = static_cast<int32_t>(std::lround(kRimDir.y * kQ14));
        const int32_t rimZ = static_cast<int32_t>(std::lround(kRimDir.z * kQ14));
        const int32_t hKeyX = static_cast<int32_t>(std::lround(hKey.x * kQ14));
        const int32_t hKeyY = static_cast<int32_t>(std::lround(hKey.y * kQ14));
        const int32_t hKeyZ = static_cast<int32_t>(std::lround(hKey.z * kQ14));
        const int32_t vxQ14 = static_cast<int32_t>(std::lround(viewDir.x * kQ14));
        const int32_t vyQ14 = static_cast<int32_t>(std::lround(viewDir.y * kQ14));
        const int32_t vzQ14 = static_cast<int32_t>(std::lround(viewDir.z * kQ14));

        const float diffWrap = 1.0f - 0.35f * mat.metallic;
        const int32_t keyScaleQ14 = static_cast<int32_t>(std::lround(diffWrap * 0.88f * kQ14));
        const int32_t fillScaleQ14 = static_cast<int32_t>(std::lround(diffWrap * 0.34f * kQ14));
        const int32_t rimScaleQ14 = static_cast<int32_t>(std::lround((0.18f + 0.30f * mat.metallic) * kQ14));
        const int32_t specScaleQ14 = static_cast<int32_t>(std::lround(mat.specular * kQ14));
        const int32_t fresnelScaleQ14 = static_cast<int32_t>(std::lround(mat.metallic * 0.28f * kQ14));

        // Fast integer power-of-2 / 24 tier for Blinn-Phong exponent (zero std::pow calls).
        const int specTier = (mat.shininess <= 12.0f) ? 0
                           : (mat.shininess <= 20.0f) ? 1
                           : (mat.shininess <= 28.0f) ? 2 : 3;

        const int32_t br = static_cast<int32_t>(mat.base.r);
        const int32_t bg = static_cast<int32_t>(mat.base.g);
        const int32_t bb = static_cast<int32_t>(mat.base.b);

        const float brf = static_cast<float>(mat.base.r) / 255.0f;
        const float bgf = static_cast<float>(mat.base.g) / 255.0f;
        const float bbf = static_cast<float>(mat.base.b) / 255.0f;
        const int32_t sr255 = static_cast<int32_t>(std::lround((1.0f - mat.metallic * (1.0f - brf)) * 1.05f * 255.0f));
        const int32_t sg255 = static_cast<int32_t>(std::lround((1.0f - mat.metallic * (1.0f - bgf)) * 1.02f * 255.0f));
        const int32_t sb255 = static_cast<int32_t>(std::lround((1.0f - mat.metallic * (1.0f - bbf)) * 0.98f * 255.0f));

        const float maxDx = static_cast<float>(maxX - minX);
        const float startX = static_cast<float>(minX) + 0.5f - v2.sx;

        for (int py = minY; py <= maxY; ++py)
        {
            const float cy = static_cast<float>(py) + 0.5f - v2.sy;
            const float w0Base = a0 * startX + b0 * cy;
            const float w1Base = a1 * startX + b1 * cy;
            const float w2Base = 1.0f - w0Base - w1Base;

            float lo = 0.0f;
            float hi = maxDx;
            if (!ClipSpanEdge(w0Base, a0, invA0, lo, hi) ||
                !ClipSpanEdge(w1Base, a1, invA1, lo, hi) ||
                !ClipSpanEdge(w2Base, a2, invA2, lo, hi))
            {
                continue;
            }

            const int dxL = static_cast<int>(std::ceil(lo));
            const int dxR = static_cast<int>(std::floor(hi));
            if (dxL > dxR)
            {
                continue;
            }

            const int spanL = minX + dxL;
            const int spanR = minX + dxR;
            const float fDxL = static_cast<float>(dxL);
            const float w0L = w0Base + a0 * fDxL;
            const float w1L = w1Base + a1 * fDxL;
            const float w2L = 1.0f - w0L - w1L;

            int32_t zFx = static_cast<int32_t>((w0L * z0 + w1L * z1 + w2L * z2) * kZFxScale) + kZFxHalf;
            int32_t nxFx = static_cast<int32_t>(w0L * nx0 + w1L * nx1 + w2L * nx2);
            int32_t nyFx = static_cast<int32_t>(w0L * ny0 + w1L * ny1 + w2L * ny2);
            int32_t nzFx = static_cast<int32_t>(w0L * nz0 + w1L * nz1 + w2L * nz2);

            uint32_t* row = m_pixels + py * m_stridePixels;
            uint16_t* zrow = m_zbuf.data() + static_cast<size_t>(py) * static_cast<size_t>(m_width);

            for (int px = spanL; px <= spanR; ++px, zFx += dzdxFx, nxFx += dnxdxFx, nyFx += dnydxFx, nzFx += dnzdxFx)
            {
                const int32_t zVal = zFx >> kZShift;
                if (zVal <= static_cast<int32_t>(zrow[px]))
                {
                    continue;
                }
                zrow[px] = static_cast<uint16_t>(zVal > 65535 ? 65535 : zVal);

                // Shift Q11.20 -> Q14 and renormalize via 1-step Taylor rsqrt around 1.0: (3 - len2) / 2.
                int32_t nx = nxFx >> 6;
                int32_t ny = nyFx >> 6;
                int32_t nz = nzFx >> 6;
                const int32_t len2 = (nx * nx + ny * ny + nz * nz) >> 14;
                const int32_t invLen = (49152 - len2) >> 1;
                nx = (nx * invLen) >> 14;
                ny = (ny * invLen) >> 14;
                nz = (nz * invLen) >> 14;

                int32_t ndlKey = (nx * keyX + ny * keyY + nz * keyZ) >> 14;
                int32_t ndlFill = (nx * fillX + ny * fillY + nz * fillZ) >> 14;
                int32_t ndlRim = (nx * rimX + ny * rimY + nz * rimZ) >> 14;
                if (ndlKey < 0) ndlKey = 0;
                if (ndlFill < 0) ndlFill = 0;
                if (ndlRim < 0) ndlRim = 0;

                // amb = 0.14 + 0.10 * (0.5 + 0.5 * nz) = 0.19 + 0.05 * nz in Q14
                const int32_t amb = 3113 + ((nz * 819) >> 14);
                const int32_t keyTerm = (ndlKey * keyScaleQ14) >> 14;
                const int32_t fillTerm = (ndlFill * fillScaleQ14) >> 14;
                const int32_t rimTerm = (ndlRim * rimScaleQ14) >> 14;

                // Warm key (1.05, 1.00, 0.92) + cool sky fill (0.76, 0.94, 1.18)
                const int32_t diffR = amb + ((keyTerm * 17203 + fillTerm * 12452) >> 14);
                const int32_t diffG = amb + keyTerm + ((fillTerm * 15401) >> 14);
                const int32_t diffB = amb + ((keyTerm * 15073 + fillTerm * 19333) >> 14);

                int32_t spec = 0;
                if (specScaleQ14 > 0)
                {
                    const int32_t ndh = (nx * hKeyX + ny * hKeyY + nz * hKeyZ) >> 14;
                    if (ndh > 8192)
                    {
                        int32_t p = (ndh * ndh) >> 14; // ^2
                        p = (p * p) >> 14;             // ^4
                        p = (p * p) >> 14;             // ^8
                        if (specTier >= 1)
                        {
                            const int32_t p8 = p;
                            p = (p * p) >> 14;         // ^16
                            if (specTier == 2)      p = (p * p8) >> 14; // ^24
                            else if (specTier >= 3) p = (p * p) >> 14;  // ^32
                        }
                        spec += (p * specScaleQ14) >> 14;
                    }
                }

                if (fresnelScaleQ14 > 0)
                {
                    int32_t ndv = (nx * vxQ14 + ny * vyQ14 + nz * vzQ14) >> 14;
                    if (ndv < 0) ndv = 0;
                    if (ndv < 16384)
                    {
                        const int32_t f = 16384 - ndv;
                        const int32_t f2 = (f * f) >> 14;
                        const int32_t f3 = (f2 * f) >> 14;
                        spec += (f3 * fresnelScaleQ14) >> 14;
                    }
                }

                // Warm amber-white rim accent (1.12, 0.96, 0.78)
                const int32_t specR = spec + ((rimTerm * 18350) >> 14);
                const int32_t specG = spec + ((rimTerm * 15729) >> 14);
                const int32_t specB = spec + ((rimTerm * 12780) >> 14);

                // 2x2 ordered Bayer dither eliminates 16-bit RGB565 banding on smooth gradients.
                static constexpr int8_t kDitherRB[4] = {-3, 1, 3, -1};
                static constexpr int8_t kDitherG[4] = {-1, 1, 1, -1};
                const int dIdx = (px & 1) | ((py & 1) << 1);

                int32_t cr = ((br * diffR + sr255 * specR + 8192) >> 14) + kDitherRB[dIdx];
                int32_t cg = ((bg * diffG + sg255 * specG + 8192) >> 14) + kDitherG[dIdx];
                int32_t cb = ((bb * diffB + sb255 * specB + 8192) >> 14) + kDitherRB[dIdx];
                if (cr > 255) cr = 255; else if (cr < 0) cr = 0;
                if (cg > 255) cg = 255; else if (cg < 0) cg = 0;
                if (cb > 255) cb = 255; else if (cb < 0) cb = 0;
                row[px] = 0xFF000000u | (static_cast<uint32_t>(cr) << 16)
                                      | (static_cast<uint32_t>(cg) << 8)
                                      | static_cast<uint32_t>(cb);
            }
        }
    }

    void Renderer::DrawTrianglePhong(const Vec3& v0, const Vec3& n0,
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

        PhongVert pv0, pv1, pv2;
        if (!Project(v0, pv0.sx, pv0.sy, pv0.depth) ||
            !Project(v1, pv1.sx, pv1.sy, pv1.depth) ||
            !Project(v2, pv2.sx, pv2.sy, pv2.depth))
        {
            return;
        }

        const Vec3 un0 = Normalize(n0);
        const Vec3 un1 = Normalize(n1);
        const Vec3 un2 = Normalize(n2);
        pv0.nx = un0.x; pv0.ny = un0.y; pv0.nz = un0.z;
        pv1.nx = un1.x; pv1.ny = un1.y; pv1.nz = un1.z;
        pv2.nx = un2.x; pv2.ny = un2.y; pv2.nz = un2.z;

        const Vec3 viewDir = Normalize(m_camPos - center);
        RasterizeTrianglePhong(pv0, pv1, pv2, viewDir, mat);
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

            if (m_shading == Shading::Phong)
            {
                DrawTrianglePhong(p0, n0, p1, n1, p2, n1, mat);
                DrawTrianglePhong(p0, n0, p2, n1, p3, n0, mat);
            }
            else
            {
                DrawTriangleGouraud(p0, n0, p1, n1, p2, n1, mat);
                DrawTriangleGouraud(p0, n0, p2, n1, p3, n0, mat);
            }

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
            if (m_shading == Shading::Phong)
            {
                DrawTrianglePhong(ib1, ni1, ib0, ni0, it0, ni0, innerMat);
                DrawTrianglePhong(ib1, ni1, it0, ni0, it1, ni1, innerMat);
            }
            else
            {
                DrawTriangleGouraud(ib1, ni1, ib0, ni0, it0, ni0, innerMat);
                DrawTriangleGouraud(ib1, ni1, it0, ni0, it1, ni1, innerMat);
            }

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

        const int steps = std::max(1, static_cast<int>(std::ceil(std::max(std::fabs(cdx), std::fabs(cdy)))));
        const float invSteps = 1.0f / static_cast<float>(steps);

        const float za = DepthToZNorm(cz0 + zBias);
        const float zb = DepthToZNorm(cz0 + cdz + zBias);

        int32_t xFx = static_cast<int32_t>(cx0 * 65536.0f) + 0x8000;
        int32_t yFx = static_cast<int32_t>(cy0 * 65536.0f) + 0x8000;
        const int32_t dxFx = static_cast<int32_t>(std::lround(cdx * invSteps * 65536.0f));
        const int32_t dyFx = static_cast<int32_t>(std::lround(cdy * invSteps * 65536.0f));

        int32_t zFx = static_cast<int32_t>(za * kZFxScale) + kZFxHalf;
        const int32_t dzFx = static_cast<int32_t>(std::lround((zb - za) * invSteps * kZFxScale));

        if (r == 0)
        {
            for (int i = 0; i <= steps; ++i, xFx += dxFx, yFx += dyFx, zFx += dzFx)
            {
                const int32_t zVal = zFx >> kZShift;
                const uint16_t z16 = static_cast<uint16_t>(zVal <= 0 ? 0 : (zVal >= 65535 ? 65535 : zVal));
                PutPixelU16(xFx >> 16, yFx >> 16, z16, argb);
            }
        }
        else
        {
            for (int i = 0; i <= steps; ++i, xFx += dxFx, yFx += dyFx, zFx += dzFx)
            {
                const int px = xFx >> 16;
                const int py = yFx >> 16;
                const int32_t zVal = zFx >> kZShift;
                const uint16_t z16 = static_cast<uint16_t>(zVal <= 0 ? 0 : (zVal >= 65535 ? 65535 : zVal));
                for (int oy = -r; oy <= r; ++oy)
                {
                    for (int ox = -r; ox <= r; ++ox)
                    {
                        PutPixelU16(px + ox, py + oy, z16, argb);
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
