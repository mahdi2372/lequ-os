#pragma once
#include "D3DContext.hpp"
#include "../core/Types.hpp"
#include <string>
#include <unordered_map>

namespace lequ {

class GlassRenderer {
public:
    bool Init(D3DContext* ctx);
    void Shutdown();

    static D2D1_COLOR_F ToD2D(const ColorF& c, float alphaOverride = -1.0f);

    // Draws a macOS Tahoe-style Liquid Glass capsule/panel with specular rim, inner depth & glow
    void DrawLiquidGlassPanel(const D2D1_RECT_F& rc, float radius, const ThemePreset& theme,
                              float hoverGlow = 0.0f, float opacityMul = 1.0f);

    // Draws a rounded tactile glass pill button
    void DrawGlassButton(const D2D1_RECT_F& rc, float radius, const std::wstring& label,
                         const ThemePreset& theme, bool hovered, bool active, float fontSize = 13.0f);

    // Draws the signature refractive "Lequ OS" droplet emblem
    void DrawLequEmblem(float cx, float cy, float radius, const ThemePreset& theme, float timeSec);

    // Draws crisp text with DirectWrite
    void DrawTextStr(const std::wstring& text, const D2D1_RECT_F& rc, float size, DWRITE_FONT_WEIGHT weight,
                     const ColorF& col, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
                     DWRITE_PARAGRAPH_ALIGNMENT valign = DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // Extracts & caches crisp 256px app icons for Dock, Launchpad & Spotlight
    ID2D1Bitmap1* GetOrLoadAppIcon(const std::wstring& targetPath);

    // Direct2D text format cache
    IDWriteTextFormat* GetFormat(float size, DWRITE_FONT_WEIGHT weight);

private:
    D3DContext* ctx_ = nullptr;
    std::unordered_map<uint64_t, ComPtr<IDWriteTextFormat>> formats_;
    std::unordered_map<std::wstring, ComPtr<ID2D1Bitmap1>> iconCache_;
};

} // namespace lequ
