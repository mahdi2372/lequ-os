#include "ControlCenter.hpp"
#include <algorithm>
#include <cstdio>

namespace lequ {

ControlCenter* ControlCenter::s_inst_ = nullptr;

LRESULT CALLBACK ControlCenter::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_KILLFOCUS:
            self->Hide();
            return 0;
        case WM_LBUTTONDOWN: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dipX = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            int dipY = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
            SetCapture(hwnd);
            self->HandleDrag(dipX, dipY);
            self->HandleClick(dipX, dipY, self->cachedCfg_);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (self->draggingMaster_ || self->draggingAppIdx_ >= 0) {
                float scale = D3DContext::GetDpiScaleForWindow(hwnd);
                int dipX = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
                int dipY = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
                self->HandleDrag(dipX, dipY);
            }
            return 0;
        case WM_LBUTTONUP:
            self->draggingMaster_ = false;
            self->draggingAppIdx_ = -1;
            ReleaseCapture();
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool ControlCenter::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, AudioEngine* audio,
                           const HardwareInfo& hw, ControlCenterCallbacks cb) {
    hInst_ = hInst;
    ctx_ = ctx;
    glass_ = glass;
    audio_ = audio;
    hw_ = hw;
    cb_ = std::move(cb);
    s_inst_ = this;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst_;
    wc.lpfnWndProc = WndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LequControlCenterClass";
    RegisterClassExW(&wc);

    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);
    float dpi = D3DContext::GetPrimaryMonitorDpiScale();

    winW_ = static_cast<int>(368 * dpi);
    winH_ = static_cast<int>(478 * dpi);
    int x = mi.rcMonitor.right - winW_ - static_cast<int>(14 * dpi);
    int y = mi.rcMonitor.top + static_cast<int>(52 * dpi);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP,
        L"LequControlCenterClass", L"Lequ Control Center", WS_POPUP,
        x, y, winW_, winH_, nullptr, nullptr, hInst_, nullptr);
    if (!hwnd_) return false;
    D3DContext::ApplyNativeGlassBackdrop(hwnd_, 12, false, true, hw.isWindows11);
    return ctx_->CreateCompSurface(hwnd_, winW_, winH_, surf_);
}

void ControlCenter::Shutdown() {
    if (ctx_) ctx_->DestroyCompSurface(surf_);
    if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    s_inst_ = nullptr;
}

void ControlCenter::Toggle() {
    if (open_) {
        Hide();
        return;
    }
    if (GetTickCount64() - lastClosedTick_ < 200) return;
    open_ = true;
    sessionRefreshTimer_ = 99.0f;
    needsRedraw_ = true;
    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void ControlCenter::Hide() {
    if (open_) lastClosedTick_ = GetTickCount64();
    open_ = false;
    draggingMaster_ = false;
    draggingAppIdx_ = -1;
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

void ControlCenter::HandleDrag(int dipX, int dipY) {
    if (!audio_) return;
    // Master volume slider track: x = 22..346, y = 172..196
    if (draggingMaster_ || (dipY >= 166 && dipY <= 202 && dipX >= 22 && dipX <= 346)) {
        draggingMaster_ = true;
        float v = std::clamp(static_cast<float>(dipX - 28) / 312.0f, 0.0f, 1.0f);
        audio_->SetMasterVolume(v);
        needsRedraw_ = true;
        return;
    }

    // Per-app volume sliders starting around y = 240, 32px spacing
    for (int i = 0; i < static_cast<int>(std::min<size_t>(4, appSessions_.size())); ++i) {
        int rowY = 236 + i * 32;
        if (draggingAppIdx_ == i || (draggingAppIdx_ < 0 && dipY >= rowY && dipY <= rowY + 26 && dipX >= 145 && dipX <= 344)) {
            draggingAppIdx_ = i;
            float v = std::clamp(static_cast<float>(dipX - 150) / 188.0f, 0.0f, 1.0f);
            appSessions_[i].volume = v;
            audio_->SetAppSessionVolume(appSessions_[i].pid, v);
            needsRedraw_ = true;
            return;
        }
    }
}

void ControlCenter::HandleClick(int dipX, int dipY, const AppConfig& cfg) {
    // Top grid tiles (2x2)
    // Left column (16..178), Right column (188..352)
    if (dipY >= 52 && dipY <= 98) {
        if (dipX >= 16 && dipX <= 178 && cb_.onToggleFocusMode) cb_.onToggleFocusMode();
        else if (dipX >= 188 && dipX <= 352 && cb_.onToggleGlassifier) cb_.onToggleGlassifier();
        needsRedraw_ = true;
        return;
    }
    if (dipY >= 106 && dipY <= 152) {
        if (dipX >= 16 && dipX <= 178 && cb_.onToggleMusicReactive) cb_.onToggleMusicReactive();
        else if (dipX >= 188 && dipX <= 352 && cb_.onToggleWidgets) cb_.onToggleWidgets();
        needsRedraw_ = true;
        return;
    }

    // Performance tier pills (y = 374..408)
    if (dipY >= 374 && dipY <= 408) {
        if (dipX >= 16 && dipX <= 98 && cb_.onSelectTier) cb_.onSelectTier(RenderTier::UltraEco);
        else if (dipX >= 102 && dipX <= 182 && cb_.onSelectTier) cb_.onSelectTier(RenderTier::Lite);
        else if (dipX >= 186 && dipX <= 268 && cb_.onSelectTier) cb_.onSelectTier(RenderTier::Balanced);
        else if (dipX >= 272 && dipX <= 352 && cb_.onSelectTier) cb_.onSelectTier(RenderTier::Ultra);
        needsRedraw_ = true;
        return;
    }

    // Bottom action bar (y = 424..462)
    if (dipY >= 424 && dipY <= 462) {
        if (dipX >= 16 && dipX <= 178) {
            Hide();
            if (cb_.onOpenStudio) cb_.onOpenStudio();
        } else if (dipX >= 188 && dipX <= 352) {
            Hide();
            if (cb_.onRestoreWindows) cb_.onRestoreWindows();
        }
        return;
    }
    (void)cfg;
}

void ControlCenter::UpdateAndRender(float dt, const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw) {
    cachedCfg_ = cfg;
    if (!open_ || !hwnd_ || !ctx_ || !glass_) return;

    sessionRefreshTimer_ += dt;
    if (sessionRefreshTimer_ >= 1.5f) {
        sessionRefreshTimer_ = 0.0f;
        if (audio_) appSessions_ = audio_->EnumerateAppSessions();
        needsRedraw_ = true;
    }

    if (!needsRedraw_) return;
    needsRedraw_ = false;

    D3DContext::ApplyNativeGlassBackdrop(hwnd_, 12, theme.darkMode, true, hw.isWindows11);
    if (!ctx_->BeginDraw(surf_)) return;

    float w = static_cast<float>(surf_.width) / surf_.dpiScale;
    float h = static_cast<float>(surf_.height) / surf_.dpiScale;

    glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, 12.0f, theme, 0.25f);

    const ColorF textMain = theme.darkMode ? ColorF{ 0.97f, 0.98f, 1.0f, 0.96f } : ColorF{ 0.08f, 0.12f, 0.20f, 0.96f };
    const ColorF textSub = theme.darkMode ? ColorF{ 0.78f, 0.86f, 0.96f, 0.78f } : ColorF{ 0.22f, 0.30f, 0.42f, 0.82f };

    glass_->DrawTextStr(L"Lequ Control Center", { 18.0f, 14.0f, w - 18.0f, 40.0f }, 15.0f,
                        DWRITE_FONT_WEIGHT_BOLD, textMain);

    glass_->DrawGlassButton({ 16, 52, 178, 98 }, 14.0f,
                            cfg.gamingFocusMode ? L"⚡ Focus: ON" : L"⚡ Focus / Game",
                            theme, false, cfg.gamingFocusMode, 12.5f);
    glass_->DrawGlassButton({ 188, 52, 352, 98 }, 14.0f,
                            cfg.windowGlassifier ? L"◈ Glass Apps: ON" : L"◈ Glass Apps: OFF",
                            theme, false, cfg.windowGlassifier, 12.5f);
    glass_->DrawGlassButton({ 16, 106, 178, 152 }, 14.0f,
                            cfg.musicReactive ? L"♫ Audio Beat: ON" : L"♫ Audio Beat: OFF",
                            theme, false, cfg.musicReactive, 12.5f);
    glass_->DrawGlassButton({ 188, 106, 352, 152 }, 14.0f,
                            cfg.widgets.enabled ? L"◫ Widgets: ON" : L"◫ Widgets: OFF",
                            theme, false, cfg.widgets.enabled, 12.5f);

    // Master Volume Glass Slider
    auto* dc = ctx_->D2DContext();
    float vol = audio_ ? audio_->GetMasterVolume() : 0.5f;
    wchar_t volTxt[48];
    std::swprintf(volTxt, 48, L"Master Sound  %.0f%%", vol * 100.0f);
    glass_->DrawTextStr(volTxt, { 20.0f, 160.0f, w - 20.0f, 180.0f }, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, textSub);

    D2D1_RECT_F tr = { 22.0f, 184.0f, 346.0f, 198.0f };
    ComPtr<ID2D1SolidColorBrush> trBr, fgBr;
    dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.20f), &trBr);
    dc->CreateSolidColorBrush(GlassRenderer::ToD2D(theme.accentGlow, 0.94f), &fgBr);
    if (trBr) dc->FillRoundedRectangle(D2D1::RoundedRect(tr, 7.0f, 7.0f), trBr.Get());
    if (fgBr) {
        float fw = std::max(14.0f, (tr.right - tr.left) * vol);
        dc->FillRoundedRectangle(D2D1::RoundedRect({ tr.left, tr.top, tr.left + fw, tr.bottom }, 7.0f, 7.0f), fgBr.Get());
    }

    // Per-App Audio Mixer
    glass_->DrawTextStr(L"App Volume Mixer", { 20.0f, 212.0f, w - 20.0f, 232.0f }, 12.0f,
                        DWRITE_FONT_WEIGHT_SEMI_BOLD, textSub);
    if (appSessions_.empty()) {
        glass_->DrawTextStr(L"No active app audio streams", { 20.0f, 240.0f, w - 20.0f, 266.0f }, 12.0f,
                            DWRITE_FONT_WEIGHT_NORMAL, textSub);
    } else {
        for (int i = 0; i < static_cast<int>(std::min<size_t>(4, appSessions_.size())); ++i) {
            float ry = static_cast<float>(238 + i * 32);
            glass_->DrawTextStr(appSessions_[i].name, { 20.0f, ry, 142.0f, ry + 22.0f }, 12.0f,
                                DWRITE_FONT_WEIGHT_MEDIUM, textMain);
            D2D1_RECT_F rTr = { 150.0f, ry + 6.0f, 342.0f, ry + 16.0f };
            if (trBr) dc->FillRoundedRectangle(D2D1::RoundedRect(rTr, 5.0f, 5.0f), trBr.Get());
            if (fgBr) {
                float rw = std::max(10.0f, (rTr.right - rTr.left) * appSessions_[i].volume);
                dc->FillRoundedRectangle(D2D1::RoundedRect({ rTr.left, rTr.top, rTr.left + rw, rTr.bottom }, 5.0f, 5.0f), fgBr.Get());
            }
        }
    }

    // Performance Tier Switcher
    RenderTier curTier = EffectiveTier(cfg, hw);
    glass_->DrawTextStr(L"Performance Tier (Low-End Safe)", { 20.0f, 352.0f, w - 20.0f, 372.0f }, 11.5f,
                        DWRITE_FONT_WEIGHT_SEMI_BOLD, textSub);
    glass_->DrawGlassButton({ 16, 374, 98, 408 }, 11.0f, L"Eco", theme, false, curTier == RenderTier::UltraEco, 12.0f);
    glass_->DrawGlassButton({ 102, 374, 182, 408 }, 11.0f, L"Lite", theme, false, curTier == RenderTier::Lite, 12.0f);
    glass_->DrawGlassButton({ 186, 374, 268, 408 }, 11.0f, L"Balanced", theme, false, curTier == RenderTier::Balanced, 12.0f);
    glass_->DrawGlassButton({ 272, 374, 352, 408 }, 11.0f, L"Ultra", theme, false, curTier == RenderTier::Ultra, 12.0f);

    // Bottom Actions
    glass_->DrawGlassButton({ 16, 424, 178, 462 }, 13.0f, L"⚙ Open Studio", theme, false, false, 12.5f);
    glass_->DrawGlassButton({ 188, 424, 352, 462 }, 13.0f, L"↺ Restore Win", theme, false, false, 12.5f);

    ctx_->EndDraw(surf_);
}

} // namespace lequ
