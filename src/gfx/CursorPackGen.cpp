#include "CursorPackGen.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <vector>

namespace lequ {

namespace {

#pragma pack(push, 1)
struct CurDir {
    uint16_t reserved = 0;
    uint16_t type = 2; // 2 = cursor
    uint16_t count = 1;
};
struct CurDirEntry {
    uint8_t width = 32;
    uint8_t height = 32;
    uint8_t colorCount = 0;
    uint8_t reserved = 0;
    uint16_t hotspotX = 0;
    uint16_t hotspotY = 0;
    uint32_t bytesInRes = 0;
    uint32_t imageOffset = 22;
};
#pragma pack(pop)

// Signed distance to a triangle
float SdTriangle(float px, float py, float ax, float ay, float bx, float by, float cx, float cy) {
    auto dot2 = [](float x, float y) { return x * x + y * y; };
    float e0x = bx - ax, e0y = by - ay;
    float e1x = cx - bx, e1y = cy - by;
    float e2x = ax - cx, e2y = ay - cy;
    float v0x = px - ax, v0y = py - ay;
    float v1x = px - bx, v1y = py - by;
    float v2x = px - cx, v2y = py - cy;

    auto clamp01 = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
    float t0 = clamp01((v0x * e0x + v0y * e0y) / std::max(0.0001f, dot2(e0x, e0y)));
    float t1 = clamp01((v1x * e1x + v1y * e1y) / std::max(0.0001f, dot2(e1x, e1y)));
    float t2 = clamp01((v2x * e2x + v2y * e2y) / std::max(0.0001f, dot2(e2x, e2y)));

    float pq0x = v0x - e0x * t0, pq0y = v0y - e0y * t0;
    float pq1x = v1x - e1x * t1, pq1y = v1y - e1y * t1;
    float pq2x = v2x - e2x * t2, pq2y = v2y - e2y * t2;

    float s = (e0x * e2y - e0y * e2x) >= 0.0f ? 1.0f : -1.0f;
    float d0x = dot2(pq0x, pq0y), d0y = s * (v0x * e0y - v0y * e0x);
    float d1x = dot2(pq1x, pq1y), d1y = s * (v1x * e1y - v1y * e1x);
    float d2x = dot2(pq2x, pq2y), d2y = s * (v2x * e2y - v2y * e2x);

    float dx = std::min({ d0x, d1x, d2x });
    float dy = std::min({ d0y, d1y, d2y });
    return -std::sqrt(dx) * (dy >= 0.0f ? 1.0f : -1.0f);
}

float SdSegment(float px, float py, float ax, float ay, float bx, float by) {
    float pax = px - ax, pay = py - ay;
    float bax = bx - ax, bay = by - ay;
    float h = std::clamp((pax * bax + pay * bay) / std::max(0.0001f, bax * bax + bay * bay), 0.0f, 1.0f);
    float dx = pax - bax * h, dy = pay - bay * h;
    return std::sqrt(dx * dx + dy * dy);
}

bool WriteCurFile(const std::wstring& path, uint16_t hotX, uint16_t hotY, const std::vector<uint32_t>& topDownBGRA) {
    const uint32_t w = 32, h = 32;
    if (topDownBGRA.size() != w * h) return false;

    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = static_cast<LONG>(w);
    bih.biHeight = static_cast<LONG>(h * 2); // XOR + AND masks
    bih.biPlanes = 1;
    bih.biBitCount = 32;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = w * h * 4;

    const uint32_t andMaskSize = (w / 8) * h; // 128 bytes
    CurDir dir{};
    CurDirEntry entry{};
    entry.width = 32;
    entry.height = 32;
    entry.hotspotX = hotX;
    entry.hotspotY = hotY;
    entry.bytesInRes = sizeof(BITMAPINFOHEADER) + w * h * 4 + andMaskSize;
    entry.imageOffset = sizeof(CurDir) + sizeof(CurDirEntry);

    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(&dir), sizeof(dir));
    f.write(reinterpret_cast<const char*>(&entry), sizeof(entry));
    f.write(reinterpret_cast<const char*>(&bih), sizeof(bih));

    // DIB pixels are bottom-up
    for (int y = static_cast<int>(h) - 1; y >= 0; --y) {
        f.write(reinterpret_cast<const char*>(&topDownBGRA[static_cast<size_t>(y) * w]), w * 4);
    }
    std::vector<uint8_t> zeros(andMaskSize, 0);
    f.write(reinterpret_cast<const char*>(zeros.data()), andMaskSize);
    return static_cast<bool>(f);
}

uint32_t PackGlassPixel(float sdf, float nx, float ny, const ThemePreset& theme, bool whiteRim = true) {
    // Anti-aliased outer edge with soft drop shadow
    if (sdf > 2.2f) return 0;
    if (sdf > 0.7f) {
        // Subtle translucent shadow under glass pointer
        float sh = std::clamp(1.0f - (sdf - 0.7f) / 1.5f, 0.0f, 1.0f);
        uint8_t a = static_cast<uint8_t>(sh * 65.0f);
        return (static_cast<uint32_t>(a) << 24);
    }

    float edgeAlpha = std::clamp(1.0f - (sdf - 0.0f) / 0.75f, 0.0f, 1.0f);
    // Rim highlight on border (-0.7 .. 0.3)
    float rim = std::exp(-std::pow((sdf + 0.25f) * 2.1f, 2.0f));
    float spec = std::clamp(0.45f - nx * 0.35f - ny * 0.45f, 0.0f, 1.0f);

    ColorF base = theme.darkMode ? ColorF{ 0.14f, 0.20f, 0.34f, 0.86f } : ColorF{ 0.10f, 0.14f, 0.24f, 0.82f };
    ColorF tint = LerpColor(base, theme.accentGlow, 0.35f + 0.35f * spec);

    float r = tint.r + (whiteRim ? rim * 0.85f : 0.0f) + spec * 0.22f;
    float g = tint.g + (whiteRim ? rim * 0.90f : 0.0f) + spec * 0.24f;
    float b = tint.b + (whiteRim ? rim * 0.98f : 0.0f) + spec * 0.28f;
    float a = std::clamp(tint.a + rim * 0.18f, 0.0f, 0.97f) * edgeAlpha;

    auto cb = [](float v) -> uint32_t { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return (cb(a) << 24) | (cb(r) << 16) | (cb(g) << 8) | cb(b);
}

std::vector<uint32_t> RenderArrow(const ThemePreset& theme) {
    std::vector<uint32_t> px(32 * 32, 0);
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            float fx = x + 0.5f, fy = y + 0.5f;
            float d1 = SdTriangle(fx, fy, 4.0f, 3.0f, 4.0f, 24.0f, 12.2f, 17.5f);
            float d2 = SdTriangle(fx, fy, 4.0f, 3.0f, 12.2f, 17.5f, 18.5f, 17.2f);
            float stem = SdSegment(fx, fy, 9.8f, 17.5f, 13.6f, 26.2f) - 1.55f;
            float sdf = std::min({ d1, d2, stem });
            px[y * 32 + x] = PackGlassPixel(sdf, fx / 32.0f, fy / 32.0f, theme);
        }
    }
    return px;
}

std::vector<uint32_t> RenderHand(const ThemePreset& theme) {
    std::vector<uint32_t> px(32 * 32, 0);
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            float fx = x + 0.5f, fy = y + 0.5f;
            // Sleek glass orb pointer + ring
            float dIndex = SdSegment(fx, fy, 12.0f, 4.0f, 12.0f, 17.0f) - 2.3f;
            float dPalm = std::hypot(fx - 15.0f, fy - 18.5f) - 6.4f;
            float dF2 = SdSegment(fx, fy, 16.0f, 10.5f, 16.0f, 16.5f) - 2.1f;
            float dF3 = SdSegment(fx, fy, 19.8f, 12.0f, 19.8f, 17.0f) - 2.0f;
            float dThumb = SdSegment(fx, fy, 8.0f, 15.5f, 12.0f, 19.5f) - 2.1f;
            float sdf = std::min({ dIndex, dPalm, dF2, dF3, dThumb });
            px[y * 32 + x] = PackGlassPixel(sdf, fx / 32.0f, fy / 32.0f, theme);
        }
    }
    return px;
}

std::vector<uint32_t> RenderIBeam(const ThemePreset& theme) {
    std::vector<uint32_t> px(32 * 32, 0);
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            float fx = x + 0.5f, fy = y + 0.5f;
            float v = SdSegment(fx, fy, 16.0f, 6.0f, 16.0f, 26.0f) - 1.25f;
            float top = SdSegment(fx, fy, 11.5f, 6.0f, 20.5f, 6.0f) - 1.15f;
            float bot = SdSegment(fx, fy, 11.5f, 26.0f, 20.5f, 26.0f) - 1.15f;
            float sdf = std::min({ v, top, bot });
            px[y * 32 + x] = PackGlassPixel(sdf, fx / 32.0f, fy / 32.0f, theme);
        }
    }
    return px;
}

std::vector<uint32_t> RenderWaitRing(const ThemePreset& theme) {
    std::vector<uint32_t> px(32 * 32, 0);
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            float fx = x + 0.5f, fy = y + 0.5f;
            float r = std::hypot(fx - 16.0f, fy - 16.0f);
            float ring = std::fabs(r - 9.0f) - 2.4f;
            float centerOrb = r - 3.2f;
            float sdf = std::min(ring, centerOrb);
            px[y * 32 + x] = PackGlassPixel(sdf, fx / 32.0f, fy / 32.0f, theme);
        }
    }
    return px;
}

std::vector<uint32_t> RenderResizeArrow(const ThemePreset& theme, float angleRad, bool cross) {
    std::vector<uint32_t> px(32 * 32, 0);
    float c = std::cos(angleRad), s = std::sin(angleRad);
    auto toLocal = [&](float x, float y) -> std::pair<float, float> {
        float dx = x - 16.0f, dy = y - 16.0f;
        return { dx * c + dy * s, -dx * s + dy * c };
    };
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            auto [lx, ly] = toLocal(x + 0.5f, y + 0.5f);
            float shaft = SdSegment(lx, ly, -8.5f, 0.0f, 8.5f, 0.0f) - 1.35f;
            float h1 = SdTriangle(lx, ly, -11.5f, 0.0f, -6.5f, -4.0f, -6.5f, 4.0f);
            float h2 = SdTriangle(lx, ly, 11.5f, 0.0f, 6.5f, -4.0f, 6.5f, 4.0f);
            float sdf = std::min({ shaft, h1, h2 });
            if (cross) {
                float shaft2 = SdSegment(lx, ly, 0.0f, -8.5f, 0.0f, 8.5f) - 1.35f;
                float h3 = SdTriangle(lx, ly, 0.0f, -11.5f, -4.0f, -6.5f, 4.0f, -6.5f);
                float h4 = SdTriangle(lx, ly, 0.0f, 11.5f, -4.0f, 6.5f, 4.0f, 6.5f);
                sdf = std::min({ sdf, shaft2, h3, h4 });
            }
            px[y * 32 + x] = PackGlassPixel(sdf, (x + 0.5f) / 32.0f, (y + 0.5f) / 32.0f, theme);
        }
    }
    return px;
}

} // namespace

bool GenerateGlassCursorPack(const ThemePreset& theme, GeneratedCursorPaths& outPaths) {
    const std::wstring dir = GetLequDataDir() + L"\\cursors";
    if (!EnsureDirectoryExists(dir)) return false;

    outPaths.arrow = dir + L"\\lequ_arrow.cur";
    outPaths.hand = dir + L"\\lequ_hand.cur";
    outPaths.ibeam = dir + L"\\lequ_ibeam.cur";
    outPaths.wait = dir + L"\\lequ_wait.cur";
    outPaths.appStarting = outPaths.arrow;
    outPaths.sizeNS = dir + L"\\lequ_ns.cur";
    outPaths.sizeWE = dir + L"\\lequ_we.cur";
    outPaths.sizeNWSE = dir + L"\\lequ_nwse.cur";
    outPaths.sizeNESW = dir + L"\\lequ_nesw.cur";
    outPaths.sizeAll = dir + L"\\lequ_all.cur";

    bool ok = true;
    ok &= WriteCurFile(outPaths.arrow, 4, 3, RenderArrow(theme));
    ok &= WriteCurFile(outPaths.hand, 12, 4, RenderHand(theme));
    ok &= WriteCurFile(outPaths.ibeam, 16, 16, RenderIBeam(theme));
    ok &= WriteCurFile(outPaths.wait, 16, 16, RenderWaitRing(theme));
    ok &= WriteCurFile(outPaths.sizeWE, 16, 16, RenderResizeArrow(theme, 0.0f, false));
    ok &= WriteCurFile(outPaths.sizeNS, 16, 16, RenderResizeArrow(theme, 1.570796f, false));
    ok &= WriteCurFile(outPaths.sizeNWSE, 16, 16, RenderResizeArrow(theme, 0.785398f, false));
    ok &= WriteCurFile(outPaths.sizeNESW, 16, 16, RenderResizeArrow(theme, -0.785398f, false));
    ok &= WriteCurFile(outPaths.sizeAll, 16, 16, RenderResizeArrow(theme, 0.0f, true));
    return ok;
}

} // namespace lequ
