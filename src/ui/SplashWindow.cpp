#include "SplashWindow.hpp"
#include <algorithm>
#include <cmath>

namespace lequ {

LRESULT CALLBACK SplashWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool SplashWindow::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, bool isShellBootCurtain) {
    hInst_ = hInst;
    ctx_ = ctx;
    glass_ = glass;
    shellCurtain_ = isShellBootCurtain;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst;
    wc.lpfnWndProc = WndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LequSplashClass";
    RegisterClassExW(&wc);

    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = std::max(640, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    const int vh = std::max(480, GetSystemMetrics(SM_CYVIRTUALSCREEN));

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE,
        L"LequSplashClass", L"Lequ OS", WS_POPUP,
        vx, vy, vw, vh, nullptr, nullptr, hInst, nullptr);
    if (!hwnd_) return false;

    if (!ctx_->CreateCompSurface(hwnd_, vw, vh, surf_)) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
        return false;
    }
    return true;
}

void SplashWindow::ShowImmediate() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd_);
}

void SplashWindow::SetStatusText(const std::wstring& status, float progress01) {
    status_ = status;
    progress_ = std::clamp(progress01, 0.0f, 1.0f);
}

void SplashWindow::RenderFrame(float timeSec, const ThemePreset& theme, float opacity) {
    if (!hwnd_ || !ctx_ || !glass_) return;
    if (!ctx_->BeginDraw(surf_)) return;

    auto* dc = ctx_->D2DContext();
    const float w = static_cast<float>(surf_.width) / surf_.dpiScale;
    const float h = static_cast<float>(surf_.height) / surf_.dpiScale;

    // Deep frosted curtain backdrop (full solid during --shell-boot curtain, rich translucent otherwise)
    const float bgAlpha = shellCurtain_ ? opacity : (0.90f * opacity);
    D2D1_GRADIENT_STOP bgStops[3] = {
        { 0.0f, GlassRenderer::ToD2D(theme.bgBase, bgAlpha) },
        { 0.55f, GlassRenderer::ToD2D(LerpColor(theme.bgBase, theme.colorA, 0.42f), bgAlpha) },
        { 1.0f, GlassRenderer::ToD2D(LerpColor(theme.bgBase, theme.colorB, 0.48f), bgAlpha) }
    };
    ComPtr<ID2D1GradientStopCollection> bgCol;
    dc->CreateGradientStopCollection(bgStops, 3, &bgCol);
    ComPtr<ID2D1LinearGradientBrush> bgBrush;
    if (bgCol) {
        dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ 0, 0 }, { w, h }), bgCol.Get(), &bgBrush);
    }
    if (bgBrush) dc->FillRectangle({ 0, 0, w, h }, bgBrush.Get());

    // Primary monitor center for typography & emblem
    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const float cx = ((mi.rcMonitor.left + mi.rcMonitor.right) * 0.5f - vx) / surf_.dpiScale;
    const float cy = ((mi.rcMonitor.top + mi.rcMonitor.bottom) * 0.5f - vy) / surf_.dpiScale;

    // Flowing iridescent caustic halo rings
    for (int i = 0; i < 3; ++i) {
        float phase = timeSec * (0.9f + i * 0.25f) + i * 1.4f;
        float r = 135.0f + i * 48.0f + std::sin(phase) * 14.0f;
        ComPtr<ID2D1SolidColorBrush> ringBr;
        ColorF rc = LerpColor(theme.colorA, theme.colorC, static_cast<float>(i) * 0.45f);
        dc->CreateSolidColorBrush(GlassRenderer::ToD2D(rc, (0.18f - i * 0.04f) * opacity), &ringBr);
        if (ringBr) dc->DrawEllipse(D2D1::Ellipse({ cx, cy - 36.0f }, r, r * 0.78f), ringBr.Get(), 2.0f);
    }

    // Center Liquid Glass Card
    D2D1_RECT_F card = { cx - 220.0f, cy - 135.0f, cx + 220.0f, cy + 125.0f };
    glass_->DrawLiquidGlassPanel(card, 32.0f, theme, 0.35f, opacity);

    // Refractive Orb Emblem
    glass_->DrawLequEmblem(cx, cy - 64.0f, 34.0f, theme, timeSec);

    // Signature "Lequ OS" title with subtle shimmer sweep
    const ColorF titleCol = { 1.0f, 1.0f, 1.0f, 0.98f * opacity };
    glass_->DrawTextStr(L"Lequ OS", { cx - 200.0f, cy - 22.0f, cx + 200.0f, cy + 36.0f },
                        42.0f, DWRITE_FONT_WEIGHT_BOLD, titleCol,
                        DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    const ColorF subCol = { 0.88f, 0.94f, 1.0f, 0.82f * opacity };
    glass_->DrawTextStr(status_, { cx - 190.0f, cy + 34.0f, cx + 190.0f, cy + 64.0f },
                        13.5f, DWRITE_FONT_WEIGHT_MEDIUM, subCol,
                        DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // Frosted Liquid Progress Pill
    D2D1_RECT_F track = { cx - 125.0f, cy + 78.0f, cx + 125.0f, cy + 86.0f };
    ComPtr<ID2D1SolidColorBrush> trBr;
    dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f * opacity), &trBr);
    if (trBr) dc->FillRoundedRectangle(D2D1::RoundedRect(track, 4.0f, 4.0f), trBr.Get());

    float fillW = std::max(14.0f, (track.right - track.left) * progress_);
    D2D1_RECT_F fill = { track.left, track.top, track.left + fillW, track.bottom };
    ComPtr<ID2D1SolidColorBrush> fillBr;
    dc->CreateSolidColorBrush(GlassRenderer::ToD2D(theme.accentGlow, 0.92f * opacity), &fillBr);
    if (fillBr) dc->FillRoundedRectangle(D2D1::RoundedRect(fill, 4.0f, 4.0f), fillBr.Get());

    ctx_->EndDraw(surf_);
}

void SplashWindow::FadeOutAndClose(int durationMs, const ThemePreset& theme) {
    if (!hwnd_) return;
    ULONGLONG start = GetTickCount64();
    while (true) {
        ULONGLONG elapsed = GetTickCount64() - start;
        float t = std::clamp(static_cast<float>(elapsed) / std::max(1, durationMs), 0.0f, 1.0f);
        float alpha = 1.0f - SmoothStep(0.0f, 1.0f, t);
        RenderFrame(1.5f + t * 0.6f, theme, alpha);
        if (t >= 1.0f) break;
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(12);
    }
    Destroy();
}

void SplashWindow::Destroy() {
    if (ctx_) ctx_->DestroyCompSurface(surf_);
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

} // namespace lequ
