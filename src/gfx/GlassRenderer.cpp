#include "GlassRenderer.hpp"
#include <shellapi.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>

namespace lequ {

bool GlassRenderer::Init(D3DContext* ctx) {
    ctx_ = ctx;
    return ctx_ != nullptr;
}

void GlassRenderer::Shutdown() {
    iconCache_.clear();
    formats_.clear();
    ctx_ = nullptr;
}

D2D1_COLOR_F GlassRenderer::ToD2D(const ColorF& c, float alphaOverride) {
    return D2D1::ColorF(c.r, c.g, c.b, alphaOverride >= 0.0f ? alphaOverride : c.a);
}

IDWriteTextFormat* GlassRenderer::GetFormat(float size, DWRITE_FONT_WEIGHT weight) {
    if (!ctx_ || !ctx_->DWriteFactory()) return nullptr;
    uint64_t key = (static_cast<uint64_t>(std::lround(size * 10.0f)) << 16) | static_cast<uint64_t>(weight);
    auto it = formats_.find(key);
    if (it != formats_.end()) return it->second.Get();

    ComPtr<IDWriteTextFormat> fmt;
    if (FAILED(ctx_->DWriteFactory()->CreateTextFormat(
            L"Segoe UI Variable Display", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &fmt))) {
        ctx_->DWriteFactory()->CreateTextFormat(
            L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &fmt);
    }
    if (fmt) {
        DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        fmt->SetTrimming(&trim, nullptr);
        formats_[key] = fmt;
    }
    return fmt.Get();
}

void GlassRenderer::DrawLiquidGlassPanel(const D2D1_RECT_F& rc, float radius, const ThemePreset& theme,
                                         float hoverGlow, float opacityMul) {
    auto* dc = ctx_ ? ctx_->D2DContext() : nullptr;
    if (!dc) return;

    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, radius, radius);

    // 1. Soft outer drop shadow
    D2D1_RECT_F shRc = { rc.left - 1.0f, rc.top + 2.0f, rc.right + 1.0f, rc.bottom + 5.0f };
    ComPtr<ID2D1SolidColorBrush> shBrush;
    dc->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.22f * opacityMul), &shBrush);
    if (shBrush) dc->FillRoundedRectangle(D2D1::RoundedRect(shRc, radius + 2.0f, radius + 2.0f), shBrush.Get());

    // 2. Translucent frosted glass vertical gradient fill
    ColorF topCol = theme.darkMode
        ? LerpColor({ 0.14f, 0.18f, 0.28f, 0.62f }, theme.colorA, 0.16f + hoverGlow * 0.12f)
        : LerpColor({ 0.96f, 0.98f, 1.00f, 0.44f }, theme.colorA, 0.12f + hoverGlow * 0.14f);
    ColorF botCol = theme.darkMode
        ? LerpColor({ 0.07f, 0.09f, 0.15f, 0.56f }, theme.colorB, 0.14f)
        : LerpColor({ 0.86f, 0.92f, 0.99f, 0.30f }, theme.colorB, 0.14f);

    topCol.a *= opacityMul;
    botCol.a *= opacityMul;

    D2D1_GRADIENT_STOP stops[2] = {
        { 0.0f, ToD2D(topCol) },
        { 1.0f, ToD2D(botCol) }
    };
    ComPtr<ID2D1GradientStopCollection> stopCol;
    dc->CreateGradientStopCollection(stops, 2, &stopCol);
    ComPtr<ID2D1LinearGradientBrush> fillBrush;
    if (stopCol) {
        dc->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties({ rc.left, rc.top }, { rc.left, rc.bottom }),
            stopCol.Get(), &fillBrush);
    }
    if (fillBrush) dc->FillRoundedRectangle(rr, fillBrush.Get());

    // 3. Top inner liquid specular sheen
    const float h = rc.bottom - rc.top;
    D2D1_RECT_F sheenRc = { rc.left + 2.0f, rc.top + 1.5f, rc.right - 2.0f, rc.top + std::min(h * 0.48f, 28.0f) };
    D2D1_GRADIENT_STOP shStops[2] = {
        { 0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, (theme.darkMode ? 0.18f : 0.34f) * opacityMul) },
        { 1.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f) }
    };
    ComPtr<ID2D1GradientStopCollection> shStopCol;
    dc->CreateGradientStopCollection(shStops, 2, &shStopCol);
    ComPtr<ID2D1LinearGradientBrush> sheenBrush;
    if (shStopCol) {
        dc->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties({ sheenRc.left, sheenRc.top }, { sheenRc.left, sheenRc.bottom }),
            shStopCol.Get(), &sheenBrush);
    }
    if (sheenBrush) {
        dc->FillRoundedRectangle(D2D1::RoundedRect(sheenRc, std::max(2.0f, radius - 2.0f), std::max(2.0f, radius - 2.0f)), sheenBrush.Get());
    }

    // 4. Fresnel refractive specular border (bright top-left -> iridescent accent bottom-right)
    ColorF rimStart = { 1.0f, 1.0f, 1.0f, (theme.darkMode ? 0.44f : 0.72f) * opacityMul };
    ColorF rimEnd = LerpColor(theme.accentGlow, { 1.0f, 1.0f, 1.0f, 0.25f }, 0.3f);
    rimEnd.a = (0.28f + hoverGlow * 0.45f) * opacityMul;

    D2D1_GRADIENT_STOP rimStops[2] = {
        { 0.0f, ToD2D(rimStart) },
        { 1.0f, ToD2D(rimEnd) }
    };
    ComPtr<ID2D1GradientStopCollection> rimCol;
    dc->CreateGradientStopCollection(rimStops, 2, &rimCol);
    ComPtr<ID2D1LinearGradientBrush> rimBrush;
    if (rimCol) {
        dc->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties({ rc.left, rc.top }, { rc.right, rc.bottom }),
            rimCol.Get(), &rimBrush);
    }
    if (rimBrush) dc->DrawRoundedRectangle(rr, rimBrush.Get(), 1.25f);
}

void GlassRenderer::DrawGlassButton(const D2D1_RECT_F& rc, float radius, const std::wstring& label,
                                    const ThemePreset& theme, bool hovered, bool active, float fontSize) {
    auto* dc = ctx_ ? ctx_->D2DContext() : nullptr;
    if (!dc) return;

    ColorF fill = active
        ? ColorF{ theme.accentGlow.r, theme.accentGlow.g, theme.accentGlow.b, 0.58f }
        : (hovered
            ? ColorF{ 1.0f, 1.0f, 1.0f, theme.darkMode ? 0.22f : 0.48f }
            : ColorF{ 1.0f, 1.0f, 1.0f, theme.darkMode ? 0.10f : 0.24f });

    ComPtr<ID2D1SolidColorBrush> br;
    dc->CreateSolidColorBrush(ToD2D(fill), &br);
    if (br) dc->FillRoundedRectangle(D2D1::RoundedRect(rc, radius, radius), br.Get());

    ComPtr<ID2D1SolidColorBrush> borderBr;
    dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, active ? 0.65f : (hovered ? 0.52f : 0.25f)), &borderBr);
    if (borderBr) dc->DrawRoundedRectangle(D2D1::RoundedRect(rc, radius, radius), borderBr.Get(), 1.0f);

    ColorF textCol = (theme.darkMode || active) ? ColorF{ 0.98f, 0.99f, 1.0f, 0.96f } : ColorF{ 0.08f, 0.12f, 0.20f, 0.95f };
    DrawTextStr(label, rc, fontSize, active ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_MEDIUM,
                textCol, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

void GlassRenderer::DrawLequEmblem(float cx, float cy, float radius, const ThemePreset& theme, float timeSec) {
    auto* dc = ctx_ ? ctx_->D2DContext() : nullptr;
    if (!dc) return;

    float pulse = 0.5f + 0.5f * std::sin(timeSec * 2.2f);
    D2D1_GRADIENT_STOP stops[3] = {
        { 0.0f, ToD2D(theme.colorC, 0.95f) },
        { 0.55f, ToD2D(theme.colorA, 0.92f) },
        { 1.0f, ToD2D(theme.colorB, 0.95f) }
    };
    ComPtr<ID2D1GradientStopCollection> col;
    dc->CreateGradientStopCollection(stops, 3, &col);
    ComPtr<ID2D1RadialGradientBrush> orbBrush;
    if (col) {
        dc->CreateRadialGradientBrush(
            D2D1::RadialGradientBrushProperties({ cx - radius * 0.25f, cy - radius * 0.25f }, { 0, 0 }, radius * 1.15f, radius * 1.15f),
            col.Get(), &orbBrush);
    }
    if (orbBrush) {
        dc->FillEllipse(D2D1::Ellipse({ cx, cy }, radius, radius), orbBrush.Get());
    }

    // Specular rim & subtle inner "L" droplet highlight
    ComPtr<ID2D1SolidColorBrush> rim;
    dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.55f + pulse * 0.25f), &rim);
    if (rim) {
        dc->DrawEllipse(D2D1::Ellipse({ cx, cy }, radius, radius), rim.Get(), 1.2f);
        dc->DrawEllipse(D2D1::Ellipse({ cx - radius * 0.28f, cy - radius * 0.30f }, radius * 0.22f, radius * 0.14f), rim.Get(), 1.1f);
    }
}

void GlassRenderer::DrawTextStr(const std::wstring& text, const D2D1_RECT_F& rc, float size, DWRITE_FONT_WEIGHT weight,
                                const ColorF& col, DWRITE_TEXT_ALIGNMENT align, DWRITE_PARAGRAPH_ALIGNMENT valign) {
    auto* dc = ctx_ ? ctx_->D2DContext() : nullptr;
    auto* fmt = GetFormat(size, weight);
    if (!dc || !fmt) return;

    fmt->SetTextAlignment(align);
    fmt->SetParagraphAlignment(valign);
    ComPtr<ID2D1SolidColorBrush> br;
    dc->CreateSolidColorBrush(ToD2D(col), &br);
    if (br) {
        dc->DrawText(text.c_str(), static_cast<UINT32>(text.size()), fmt, rc, br.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
}

ID2D1Bitmap1* GlassRenderer::GetOrLoadAppIcon(const std::wstring& targetPath) {
    if (!ctx_ || !ctx_->D2DContext() || !ctx_->WicFactory() || targetPath.empty()) return nullptr;
    auto it = iconCache_.find(targetPath);
    if (it != iconCache_.end()) return it->second.Get();

    HICON hIcon = nullptr;
    std::wstring resolved = targetPath;
    if (resolved.find(L'\\') == std::wstring::npos && resolved.find(L':') == std::wstring::npos) {
        wchar_t foundPath[MAX_PATH]{};
        if (SearchPathW(nullptr, resolved.c_str(), L".exe", MAX_PATH, foundPath, nullptr) > 0) {
            resolved = foundPath;
        } else {
            std::wstring sub = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + resolved;
            DWORD sz = sizeof(foundPath);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, sub.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, foundPath, &sz) == ERROR_SUCCESS ||
                RegGetValueW(HKEY_CURRENT_USER, sub.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, foundPath, &sz) == ERROR_SUCCESS) {
                resolved = foundPath;
            }
        }
    }
    SHFILEINFOW sfi{};
    DWORD_PTR res = SHGetFileInfoW(resolved.c_str(), 0, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX);
    if (res != 0) {
        IImageList* imgList = nullptr;
        if (SUCCEEDED(SHGetImageList(SHIL_JUMBO, IID_IImageList, reinterpret_cast<void**>(&imgList))) && imgList) {
            imgList->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &hIcon);
            imgList->Release();
        }
        if (!hIcon) {
            if (SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, IID_IImageList, reinterpret_cast<void**>(&imgList))) && imgList) {
                imgList->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &hIcon);
                imgList->Release();
            }
        }
    }
    if (!hIcon) {
        SHFILEINFOW sfi2{};
        if (SHGetFileInfoW(resolved.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi2, sizeof(sfi2),
                           SHGFI_ICON | SHGFI_LARGEICON | SHGFI_USEFILEATTRIBUTES)) {
            hIcon = sfi2.hIcon;
        }
    }
    if (!hIcon) {
        hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    }

    ComPtr<ID2D1Bitmap1> d2dBmp;
    if (hIcon) {
        ComPtr<IWICBitmap> wicBmp;
        if (SUCCEEDED(ctx_->WicFactory()->CreateBitmapFromHICON(hIcon, &wicBmp)) && wicBmp) {
            ComPtr<IWICFormatConverter> conv;
            if (SUCCEEDED(ctx_->WicFactory()->CreateFormatConverter(&conv)) && conv) {
                if (SUCCEEDED(conv->Initialize(wicBmp.Get(), GUID_WICPixelFormat32bppPBGRA,
                                               WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                    ctx_->D2DContext()->CreateBitmapFromWicBitmap(conv.Get(), nullptr, &d2dBmp);
                }
            }
        }
        DestroyIcon(hIcon);
    }

    if (d2dBmp) {
        iconCache_[targetPath] = d2dBmp;
        return d2dBmp.Get();
    }
    return nullptr;
}

} // namespace lequ
