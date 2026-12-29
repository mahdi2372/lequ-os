#include "GlassRenderer.hpp"
#include <shellapi.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace lequ {

namespace {
std::wstring LowStr(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}
} // namespace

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
    dc->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.24f * opacityMul), &shBrush);
    if (shBrush) dc->FillRoundedRectangle(D2D1::RoundedRect(shRc, radius + 2.0f, radius + 2.0f), shBrush.Get());

    // 2. Translucent frosted glass vertical gradient fill
    ColorF topCol = theme.darkMode
        ? LerpColor({ 0.14f, 0.18f, 0.28f, 0.72f }, theme.colorA, 0.16f + hoverGlow * 0.12f)
        : LerpColor({ 0.96f, 0.98f, 1.00f, 0.56f }, theme.colorA, 0.12f + hoverGlow * 0.14f);
    ColorF botCol = theme.darkMode
        ? LerpColor({ 0.07f, 0.09f, 0.15f, 0.66f }, theme.colorB, 0.14f)
        : LerpColor({ 0.86f, 0.92f, 0.99f, 0.42f }, theme.colorB, 0.14f);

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
        { 0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, (theme.darkMode ? 0.20f : 0.36f) * opacityMul) },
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

    // 4. Fresnel refractive specular border
    ColorF rimStart = { 1.0f, 1.0f, 1.0f, (theme.darkMode ? 0.46f : 0.76f) * opacityMul };
    ColorF rimEnd = LerpColor(theme.accentGlow, { 1.0f, 1.0f, 1.0f, 0.28f }, 0.3f);
    rimEnd.a = (0.30f + hoverGlow * 0.45f) * opacityMul;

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
            ? ColorF{ 1.0f, 1.0f, 1.0f, theme.darkMode ? 0.24f : 0.50f }
            : ColorF{ 1.0f, 1.0f, 1.0f, theme.darkMode ? 0.11f : 0.26f });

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
    if (orbBrush) dc->FillEllipse(D2D1::Ellipse({ cx, cy }, radius, radius), orbBrush.Get());

    ComPtr<ID2D1SolidColorBrush> rim;
    dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.55f + pulse * 0.25f), &rim);
    if (rim) {
        dc->DrawEllipse(D2D1::Ellipse({ cx, cy }, radius, radius), rim.Get(), 1.2f);
        dc->DrawEllipse(D2D1::Ellipse({ cx - radius * 0.28f, cy - radius * 0.30f }, radius * 0.22f, radius * 0.14f), rim.Get(), 1.1f);
    }
}

MacIconKind GlassRenderer::ClassifyAppIcon(const std::wstring& title, const std::wstring& targetPath) {
    std::wstring t = LowStr(title);
    std::wstring p = LowStr(targetPath);
    if (p == L"builtin:launchpad" || t.find(L"launchpad") != std::wstring::npos) return MacIconKind::Launchpad;
    if (p == L"builtin:studio" || t.find(L"lequ studio") != std::wstring::npos) return MacIconKind::LequStudio;
    if (p.find(L"recyclebin") != std::wstring::npos || t.find(L"trash") != std::wstring::npos || t.find(L"recycle") != std::wstring::npos)
        return MacIconKind::Trash;
    if (p == L"explorer.exe" || t == L"files" || t == L"finder" || t == L"file explorer") return MacIconKind::Finder;
    if (p.find(L"wt.exe") != std::wstring::npos || p.find(L"cmd.exe") != std::wstring::npos ||
        p.find(L"powershell") != std::wstring::npos || t.find(L"terminal") != std::wstring::npos) return MacIconKind::Terminal;
    if (p.find(L"msedge") != std::wstring::npos || p.find(L"chrome") != std::wstring::npos ||
        p.find(L"firefox") != std::wstring::npos || p.find(L"brave") != std::wstring::npos ||
        t.find(L"safari") != std::wstring::npos || t == L"edge") return MacIconKind::SafariBrowser;
    if (p.find(L"ms-settings") != std::wstring::npos || p.find(L"control.exe") != std::wstring::npos ||
        t.find(L"settings") != std::wstring::npos) return MacIconKind::Settings;
    if (t.find(L"downloads") != std::wstring::npos) return MacIconKind::Downloads;
    return MacIconKind::None;
}

void GlassRenderer::DrawMacSquircleIcon(const D2D1_RECT_F& rc, MacIconKind kind, const ThemePreset& theme, float timeSec) {
    auto* dc = ctx_ ? ctx_->D2DContext() : nullptr;
    if (!dc) return;

    const float w = rc.right - rc.left;
    const float h = rc.bottom - rc.top;
    const float cx = (rc.left + rc.right) * 0.5f;
    const float cy = (rc.top + rc.bottom) * 0.5f;
    const float r = w * 0.24f;
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, r, r);

    auto fillGrad = [&](D2D1_COLOR_F top, D2D1_COLOR_F bot) {
        D2D1_GRADIENT_STOP st[2] = { { 0.0f, top }, { 1.0f, bot } };
        ComPtr<ID2D1GradientStopCollection> sc;
        dc->CreateGradientStopCollection(st, 2, &sc);
        ComPtr<ID2D1LinearGradientBrush> br;
        if (sc) dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ rc.left, rc.top }, { rc.left, rc.bottom }), sc.Get(), &br);
        if (br) dc->FillRoundedRectangle(rr, br.Get());
    };

    ComPtr<ID2D1SolidColorBrush> whiteBr, darkBr, accentBr;
    dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.94f), &whiteBr);
    dc->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.14f, 0.26f, 0.90f), &darkBr);
    dc->CreateSolidColorBrush(ToD2D(theme.accentGlow, 0.95f), &accentBr);

    // Subtle outer shadow
    ComPtr<ID2D1SolidColorBrush> shBr;
    dc->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.28f), &shBr);
    if (shBr) dc->FillRoundedRectangle(D2D1::RoundedRect({ rc.left, rc.top + 2.0f, rc.right, rc.bottom + 3.0f }, r, r), shBr.Get());

    switch (kind) {
        case MacIconKind::Finder: {
            // Left sky-blue half + right ice-white half clipped in squircle
            fillGrad(D2D1::ColorF(0.24f, 0.66f, 1.00f, 0.96f), D2D1::ColorF(0.10f, 0.44f, 0.92f, 0.96f));
            D2D1_RECT_F rightHalf = { cx - w * 0.02f, rc.top, rc.right, rc.bottom };
            ComPtr<ID2D1SolidColorBrush> iceBr;
            dc->CreateSolidColorBrush(D2D1::ColorF(0.92f, 0.96f, 1.00f, 0.96f), &iceBr);
            if (iceBr) {
                dc->PushAxisAlignedClip(rightHalf, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                dc->FillRoundedRectangle(rr, iceBr.Get());
                dc->PopAxisAlignedClip();
            }
            // Center nose contour + eyes + friendly smile
            if (darkBr) {
                dc->DrawLine({ cx, rc.top + h * 0.24f }, { cx - w * 0.06f, cy + h * 0.07f }, darkBr.Get(), w * 0.045f);
                dc->DrawLine({ cx - w * 0.06f, cy + h * 0.07f }, { cx + w * 0.02f, cy + h * 0.07f }, darkBr.Get(), w * 0.045f);
                dc->DrawLine({ cx - w * 0.19f, cy - h * 0.10f }, { cx - w * 0.19f, cy - h * 0.02f }, darkBr.Get(), w * 0.055f);
                dc->DrawLine({ cx + w * 0.19f, cy - h * 0.10f }, { cx + w * 0.19f, cy - h * 0.02f }, darkBr.Get(), w * 0.055f);
                // Smile arc
                dc->DrawLine({ cx - w * 0.20f, cy + h * 0.18f }, { cx, cy + h * 0.26f }, darkBr.Get(), w * 0.048f);
                dc->DrawLine({ cx, cy + h * 0.26f }, { cx + w * 0.20f, cy + h * 0.18f }, darkBr.Get(), w * 0.048f);
            }
            break;
        }
        case MacIconKind::SafariBrowser: {
            fillGrad(D2D1::ColorF(0.96f, 0.98f, 1.00f, 0.97f), D2D1::ColorF(0.84f, 0.90f, 0.97f, 0.97f));
            D2D1_GRADIENT_STOP dSt[2] = {
                { 0.0f, D2D1::ColorF(0.28f, 0.74f, 1.00f, 0.96f) },
                { 1.0f, D2D1::ColorF(0.08f, 0.42f, 0.92f, 0.96f) }
            };
            ComPtr<ID2D1GradientStopCollection> dSc;
            dc->CreateGradientStopCollection(dSt, 2, &dSc);
            ComPtr<ID2D1LinearGradientBrush> dialBr;
            if (dSc) dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ cx, rc.top }, { cx, rc.bottom }), dSc.Get(), &dialBr);
            if (dialBr) dc->FillEllipse(D2D1::Ellipse({ cx, cy }, w * 0.37f, h * 0.37f), dialBr.Get());

            // Red/white compass needle
            ComPtr<ID2D1SolidColorBrush> redBr;
            dc->CreateSolidColorBrush(D2D1::ColorF(0.98f, 0.28f, 0.26f, 0.98f), &redBr);
            if (redBr) dc->DrawLine({ cx, cy }, { cx + w * 0.19f, cy - h * 0.19f }, redBr.Get(), w * 0.085f);
            if (whiteBr) {
                dc->DrawLine({ cx, cy }, { cx - w * 0.19f, cy + h * 0.19f }, whiteBr.Get(), w * 0.085f);
                dc->FillEllipse(D2D1::Ellipse({ cx, cy }, w * 0.045f, h * 0.045f), whiteBr.Get());
            }
            break;
        }
        case MacIconKind::Terminal: {
            fillGrad(D2D1::ColorF(0.14f, 0.18f, 0.26f, 0.96f), D2D1::ColorF(0.05f, 0.07f, 0.11f, 0.97f));
            // Mini traffic dots inside terminal icon
            ComPtr<ID2D1SolidColorBrush> c1, c2, c3;
            dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.37f, 0.34f, 0.95f), &c1);
            dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.74f, 0.18f, 0.95f), &c2);
            dc->CreateSolidColorBrush(D2D1::ColorF(0.16f, 0.78f, 0.36f, 0.95f), &c3);
            float dy = rc.top + h * 0.19f;
            if (c1) dc->FillEllipse(D2D1::Ellipse({ rc.left + w * 0.22f, dy }, w * 0.04f, h * 0.04f), c1.Get());
            if (c2) dc->FillEllipse(D2D1::Ellipse({ rc.left + w * 0.34f, dy }, w * 0.04f, h * 0.04f), c2.Get());
            if (c3) dc->FillEllipse(D2D1::Ellipse({ rc.left + w * 0.46f, dy }, w * 0.04f, h * 0.04f), c3.Get());

            ComPtr<ID2D1SolidColorBrush> cyanBr;
            dc->CreateSolidColorBrush(D2D1::ColorF(0.32f, 0.92f, 0.98f, 0.98f), &cyanBr);
            if (cyanBr) {
                dc->DrawLine({ rc.left + w * 0.24f, cy - h * 0.06f }, { rc.left + w * 0.42f, cy + h * 0.08f }, cyanBr.Get(), w * 0.07f);
                dc->DrawLine({ rc.left + w * 0.42f, cy + h * 0.08f }, { rc.left + w * 0.24f, cy + h * 0.22f }, cyanBr.Get(), w * 0.07f);
                dc->DrawLine({ rc.left + w * 0.50f, cy + h * 0.22f }, { rc.left + w * 0.74f, cy + h * 0.22f }, cyanBr.Get(), w * 0.07f);
            }
            break;
        }
        case MacIconKind::Launchpad: {
            fillGrad(D2D1::ColorF(0.16f, 0.20f, 0.32f, 0.92f), D2D1::ColorF(0.08f, 0.11f, 0.19f, 0.95f));
            const D2D1_COLOR_F palette[9] = {
                D2D1::ColorF(1.00f, 0.38f, 0.48f, 0.98f), D2D1::ColorF(1.00f, 0.68f, 0.26f, 0.98f), D2D1::ColorF(0.98f, 0.86f, 0.28f, 0.98f),
                D2D1::ColorF(0.26f, 0.86f, 0.52f, 0.98f), D2D1::ColorF(0.24f, 0.80f, 0.98f, 0.98f), D2D1::ColorF(0.32f, 0.56f, 1.00f, 0.98f),
                D2D1::ColorF(0.64f, 0.42f, 1.00f, 0.98f), D2D1::ColorF(0.94f, 0.44f, 0.94f, 0.98f), D2D1::ColorF(0.92f, 0.96f, 1.00f, 0.98f)
            };
            const float step = w * 0.21f;
            const float dotR = w * 0.072f;
            for (int row = 0; row < 3; ++row) {
                for (int col = 0; col < 3; ++col) {
                    ComPtr<ID2D1SolidColorBrush> db;
                    dc->CreateSolidColorBrush(palette[row * 3 + col], &db);
                    if (db) {
                        dc->FillRoundedRectangle(D2D1::RoundedRect({
                            cx + (col - 1) * step - dotR, cy + (row - 1) * step - dotR,
                            cx + (col - 1) * step + dotR, cy + (row - 1) * step + dotR
                        }, dotR * 0.65f, dotR * 0.65f), db.Get());
                    }
                }
            }
            break;
        }
        case MacIconKind::Settings: {
            fillGrad(D2D1::ColorF(0.76f, 0.82f, 0.90f, 0.95f), D2D1::ColorF(0.44f, 0.50f, 0.60f, 0.96f));
            ComPtr<ID2D1SolidColorBrush> gearBr;
            dc->CreateSolidColorBrush(D2D1::ColorF(0.20f, 0.24f, 0.32f, 0.95f), &gearBr);
            if (gearBr) {
                for (int i = 0; i < 8; ++i) {
                    float a = static_cast<float>(i) * 0.785398f;
                    float tx = cx + std::cos(a) * w * 0.27f;
                    float ty = cy + std::sin(a) * h * 0.27f;
                    dc->FillEllipse(D2D1::Ellipse({ tx, ty }, w * 0.065f, h * 0.065f), gearBr.Get());
                }
                dc->DrawEllipse(D2D1::Ellipse({ cx, cy }, w * 0.22f, h * 0.22f), gearBr.Get(), w * 0.09f);
            }
            if (accentBr) dc->FillEllipse(D2D1::Ellipse({ cx, cy }, w * 0.09f, h * 0.09f), accentBr.Get());
            break;
        }
        case MacIconKind::Downloads: {
            fillGrad(D2D1::ColorF(0.32f, 0.74f, 1.00f, 0.95f), D2D1::ColorF(0.14f, 0.48f, 0.94f, 0.95f));
            if (whiteBr) {
                dc->DrawLine({ cx, cy - h * 0.22f }, { cx, cy + h * 0.16f }, whiteBr.Get(), w * 0.08f);
                dc->DrawLine({ cx - w * 0.16f, cy + h * 0.02f }, { cx, cy + h * 0.18f }, whiteBr.Get(), w * 0.08f);
                dc->DrawLine({ cx + w * 0.16f, cy + h * 0.02f }, { cx, cy + h * 0.18f }, whiteBr.Get(), w * 0.08f);
                dc->DrawLine({ cx - w * 0.18f, cy + h * 0.26f }, { cx + w * 0.18f, cy + h * 0.26f }, whiteBr.Get(), w * 0.07f);
            }
            break;
        }
        case MacIconKind::Trash: {
            fillGrad(D2D1::ColorF(0.84f, 0.89f, 0.96f, 0.88f), D2D1::ColorF(0.56f, 0.64f, 0.76f, 0.92f));
            if (darkBr) {
                dc->DrawLine({ cx - w * 0.22f, cy - h * 0.18f }, { cx + w * 0.22f, cy - h * 0.18f }, darkBr.Get(), w * 0.06f);
                dc->DrawLine({ cx - w * 0.16f, cy - h * 0.18f }, { cx - w * 0.13f, cy + h * 0.24f }, darkBr.Get(), w * 0.055f);
                dc->DrawLine({ cx + w * 0.16f, cy - h * 0.18f }, { cx + w * 0.13f, cy + h * 0.24f }, darkBr.Get(), w * 0.055f);
                dc->DrawLine({ cx - w * 0.13f, cy + h * 0.24f }, { cx + w * 0.13f, cy + h * 0.24f }, darkBr.Get(), w * 0.055f);
                dc->DrawLine({ cx, cy - h * 0.08f }, { cx, cy + h * 0.16f }, darkBr.Get(), w * 0.045f);
            }
            break;
        }
        case MacIconKind::LequStudio:
        default: {
            fillGrad(ToD2D(LerpColor(theme.bgBase, theme.colorA, 0.45f), 0.95f),
                     ToD2D(LerpColor(theme.bgBase, theme.colorB, 0.55f), 0.95f));
            DrawLequEmblem(cx, cy, w * 0.30f, theme, timeSec);
            break;
        }
    }

    // Specular glass border on every squircle
    ComPtr<ID2D1SolidColorBrush> rim;
    dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.62f), &rim);
    if (rim) dc->DrawRoundedRectangle(rr, rim.Get(), 1.15f);
}

void GlassRenderer::DrawAppIconSquircle(const D2D1_RECT_F& rc, const std::wstring& title, const std::wstring& targetPath,
                                        const ThemePreset& theme, float timeSec) {
    MacIconKind kind = ClassifyAppIcon(title, targetPath);
    if (kind != MacIconKind::None) {
        DrawMacSquircleIcon(rc, kind, theme, timeSec);
        return;
    }

    auto* dc = ctx_ ? ctx_->D2DContext() : nullptr;
    if (!dc) return;
    const float w = rc.right - rc.left;
    DrawLiquidGlassPanel(rc, w * 0.24f, theme, 0.32f);
    if (ID2D1Bitmap1* bmp = GetOrLoadAppIcon(targetPath)) {
        const float inset = w * 0.14f;
        dc->DrawBitmap(bmp, { rc.left + inset, rc.top + inset, rc.right - inset, rc.bottom - inset },
                       1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    } else if (!title.empty()) {
        DrawTextStr(title.substr(0, 1), rc, w * 0.44f, DWRITE_FONT_WEIGHT_BOLD,
                    { 1.0f, 1.0f, 1.0f, 0.95f }, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

void GlassRenderer::DrawMenuBarIcon(const D2D1_RECT_F& rc, MenuBarIconKind kind, const ColorF& col,
                                    float batteryPct, bool charging) {
    auto* dc = ctx_ ? ctx_->D2DContext() : nullptr;
    if (!dc) return;

    ComPtr<ID2D1SolidColorBrush> br;
    dc->CreateSolidColorBrush(ToD2D(col), &br);
    if (!br) return;

    const float cx = (rc.left + rc.right) * 0.5f;
    const float cy = (rc.top + rc.bottom) * 0.5f;

    switch (kind) {
        case MenuBarIconKind::Wifi: {
            dc->FillEllipse(D2D1::Ellipse({ cx, cy + 5.0f }, 1.6f, 1.6f), br.Get());
            for (int i = 1; i <= 3; ++i) {
                float r = static_cast<float>(i) * 3.8f;
                dc->DrawLine({ cx - r * 0.72f, cy + 5.0f - r * 0.68f }, { cx, cy + 5.0f - r }, br.Get(), 1.35f);
                dc->DrawLine({ cx, cy + 5.0f - r }, { cx + r * 0.72f, cy + 5.0f - r * 0.68f }, br.Get(), 1.35f);
            }
            break;
        }
        case MenuBarIconKind::Battery: {
            D2D1_RECT_F body = { cx - 10.0f, cy - 5.5f, cx + 8.0f, cy + 5.5f };
            dc->DrawRoundedRectangle(D2D1::RoundedRect(body, 2.5f, 2.5f), br.Get(), 1.25f);
            dc->FillRectangle({ cx + 8.5f, cy - 2.2f, cx + 10.5f, cy + 2.2f }, br.Get());
            float fillW = std::max(2.0f, 14.0f * std::clamp(batteryPct, 0.0f, 1.0f));
            if (charging) {
                ComPtr<ID2D1SolidColorBrush> chgBr;
                dc->CreateSolidColorBrush(D2D1::ColorF(0.24f, 0.88f, 0.44f, 0.96f), &chgBr);
                if (chgBr) dc->FillRoundedRectangle(D2D1::RoundedRect({ body.left + 2.0f, body.top + 2.0f, body.left + 2.0f + fillW, body.bottom - 2.0f }, 1.5f, 1.5f), chgBr.Get());
            } else {
                dc->FillRoundedRectangle(D2D1::RoundedRect({ body.left + 2.0f, body.top + 2.0f, body.left + 2.0f + fillW, body.bottom - 2.0f }, 1.5f, 1.5f), br.Get());
            }
            break;
        }
        case MenuBarIconKind::ControlCenter: {
            // Iconic macOS twin horizontal switches
            dc->DrawRoundedRectangle(D2D1::RoundedRect({ cx - 7.5f, cy - 5.5f, cx + 7.5f, cy - 0.5f }, 2.5f, 2.5f), br.Get(), 1.1f);
            dc->FillEllipse(D2D1::Ellipse({ cx + 3.5f, cy - 3.0f }, 2.2f, 2.2f), br.Get());
            dc->DrawRoundedRectangle(D2D1::RoundedRect({ cx - 7.5f, cy + 1.0f, cx + 7.5f, cy + 6.0f }, 2.5f, 2.5f), br.Get(), 1.1f);
            dc->FillEllipse(D2D1::Ellipse({ cx - 3.5f, cy + 3.5f }, 2.2f, 2.2f), br.Get());
            break;
        }
        case MenuBarIconKind::Search: {
            dc->DrawEllipse(D2D1::Ellipse({ cx - 1.5f, cy - 1.5f }, 4.8f, 4.8f), br.Get(), 1.5f);
            dc->DrawLine({ cx + 2.0f, cy + 2.0f }, { cx + 6.2f, cy + 6.2f }, br.Get(), 1.6f);
            break;
        }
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
