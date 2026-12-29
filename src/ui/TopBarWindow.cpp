#include "TopBarWindow.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lequ {

TopBarWindow* TopBarWindow::s_inst_ = nullptr;

namespace {
std::wstring QueryForegroundTitle() {
    HWND fg = GetForegroundWindow();
    if (!fg) return L"Lequ Desktop";
    wchar_t cls[64]{};
    GetClassNameW(fg, cls, 64);
    if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 || wcsncmp(cls, L"Lequ", 4) == 0) {
        return L"Lequ Desktop";
    }
    wchar_t title[128]{};
    int n = GetWindowTextW(fg, title, 128);
    if (n <= 0) return L"Lequ Desktop";
    std::wstring s(title, n);
    if (s.size() > 30) s = s.substr(0, 29) + L"…";
    return s;
}
} // namespace

LRESULT CALLBACK TopBarWindow::LeftWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (self && msg == WM_LBUTTONUP) {
        if (self->cb_.onOpenStudio) self->cb_.onOpenStudio();
        return 0;
    }
    if (self && msg == WM_MOUSEMOVE) {
        if (!self->left_.hovered) {
            self->left_.hovered = true;
            self->needsRedraw_ = true;
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
        }
    } else if (self && msg == WM_MOUSELEAVE) {
        self->left_.hovered = false;
        self->needsRedraw_ = true;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK TopBarWindow::CenterWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (self && msg == WM_LBUTTONUP) {
        if (self->cb_.onMediaPlayPause) self->cb_.onMediaPlayPause();
        return 0;
    }
    if (self && msg == WM_MOUSEMOVE) {
        if (!self->center_.hovered) {
            self->center_.hovered = true;
            self->needsRedraw_ = true;
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
        }
    } else if (self && msg == WM_MOUSELEAVE) {
        self->center_.hovered = false;
        self->needsRedraw_ = true;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK TopBarWindow::RightWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (self && msg == WM_LBUTTONUP) {
        int x = static_cast<short>(LOWORD(lp));
        float scale = D3DContext::GetDpiScaleForWindow(hwnd);
        float dipX = static_cast<float>(x) / scale;
        if (dipX < 42.0f && self->cb_.onToggleLaunchpad) self->cb_.onToggleLaunchpad();
        else if (dipX < 84.0f && self->cb_.onToggleSpotlight) self->cb_.onToggleSpotlight();
        else if (self->cb_.onToggleControlCenter) self->cb_.onToggleControlCenter();
        return 0;
    }
    if (self && msg == WM_MOUSEMOVE) {
        if (!self->right_.hovered) {
            self->right_.hovered = true;
            self->needsRedraw_ = true;
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
        }
    } else if (self && msg == WM_MOUSELEAVE) {
        self->right_.hovered = false;
        self->needsRedraw_ = true;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK TopBarWindow::OsdWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool TopBarWindow::CreatePill(PillWindow& pw, const wchar_t* cls, WNDPROC proc, int x, int y, int w, int h,
                              const HardwareInfo& hw, bool dark) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst_;
    wc.lpfnWndProc = proc;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = cls;
    RegisterClassExW(&wc);

    pw.x = x; pw.y = y; pw.w = w; pw.h = h;
    pw.hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE,
        cls, L"", WS_POPUP | WS_VISIBLE,
        x, y, w, h, nullptr, nullptr, hInst_, nullptr);
    if (!pw.hwnd) return false;
    D3DContext::ApplyNativeGlassBackdrop(pw.hwnd, h / 2, dark, true, hw.isWindows11);
    return ctx_->CreateCompSurface(pw.hwnd, w, h, pw.surf);
}

bool TopBarWindow::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, const HardwareInfo& hw, TopBarCallbacks cb) {
    hInst_ = hInst;
    ctx_ = ctx;
    glass_ = glass;
    hw_ = hw;
    cb_ = std::move(cb);
    s_inst_ = this;

    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);
    const int mw = mi.rcMonitor.right - mi.rcMonitor.left;
    const int mh = mi.rcMonitor.bottom - mi.rcMonitor.top;
    const int mx = mi.rcMonitor.left;
    const int my = mi.rcMonitor.top;

    float scale = D3DContext::GetPrimaryMonitorDpiScale();
    const int pillH = static_cast<int>(34 * scale);
    const int margin = static_cast<int>(14 * scale);
    const int leftW = static_cast<int>(136 * scale);
    const int centerW = static_cast<int>(240 * scale);
    const int rightW = static_cast<int>(236 * scale);

    bool ok = true;
    ok &= CreatePill(left_, L"LequTopLeftPill", LeftWndProc, mx + margin, my + 10, leftW, pillH, hw, false);
    ok &= CreatePill(center_, L"LequTopCenterPill", CenterWndProc, mx + (mw - centerW) / 2, my + 10, centerW, pillH, hw, false);
    ok &= CreatePill(right_, L"LequTopRightPill", RightWndProc, mx + mw - rightW - margin, my + 10, rightW, pillH, hw, false);

    // Centered Liquid Glass Volume / Brightness OSD HUD
    const int osdW = static_cast<int>(260 * scale);
    const int osdH = static_cast<int>(64 * scale);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst_;
    wc.lpfnWndProc = OsdWndProc;
    wc.lpszClassName = L"LequOsdHudClass";
    RegisterClassExW(&wc);
    osd_.x = mx + (mw - osdW) / 2;
    osd_.y = my + mh - static_cast<int>(175 * scale);
    osd_.w = osdW;
    osd_.h = osdH;
    osd_.hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
        L"LequOsdHudClass", L"", WS_POPUP,
        osd_.x, osd_.y, osdW, osdH, nullptr, nullptr, hInst_, nullptr);
    if (osd_.hwnd) {
        ctx_->CreateCompSurface(osd_.hwnd, osdW, osdH, osd_.surf);
    }

    needsRedraw_ = true;
    return ok;
}

void TopBarWindow::Shutdown() {
    auto destroyPill = [&](PillWindow& pw) {
        if (ctx_) ctx_->DestroyCompSurface(pw.surf);
        if (pw.hwnd) { DestroyWindow(pw.hwnd); pw.hwnd = nullptr; }
    };
    destroyPill(left_);
    destroyPill(center_);
    destroyPill(right_);
    destroyPill(osd_);
    s_inst_ = nullptr;
}

void TopBarWindow::SetVisible(bool visible) {
    visible_ = visible;
    int sw = visible ? SW_SHOWNOACTIVATE : SW_HIDE;
    if (left_.hwnd) ShowWindow(left_.hwnd, sw);
    if (center_.hwnd) ShowWindow(center_.hwnd, sw);
    if (right_.hwnd) ShowWindow(right_.hwnd, sw);
}

void TopBarWindow::ShowOsdToast(const std::wstring& title, float progress01) {
    osdTitle_ = title;
    osdProgress_ = std::clamp(progress01, 0.0f, 1.0f);
    osdTimer_ = 1.6f;
    osdAlphaSpring_.target = 1.0f;
    if (osd_.hwnd) ShowWindow(osd_.hwnd, SW_SHOWNOACTIVATE);
    needsRedraw_ = true;
}

void TopBarWindow::ApplyThemeBackdrop(const ThemePreset& theme, const HardwareInfo& hw) {
    if (lastDarkMode_ == theme.darkMode) return;
    lastDarkMode_ = theme.darkMode;
    D3DContext::ApplyNativeGlassBackdrop(left_.hwnd, left_.h / 2, theme.darkMode, true, hw.isWindows11);
    D3DContext::ApplyNativeGlassBackdrop(center_.hwnd, center_.h / 2, theme.darkMode, true, hw.isWindows11);
    D3DContext::ApplyNativeGlassBackdrop(right_.hwnd, right_.h / 2, theme.darkMode, true, hw.isWindows11);
    needsRedraw_ = true;
}

void TopBarWindow::UpdateAndRender(float dt, float totalTime, const AppConfig& cfg, const ThemePreset& theme,
                                   const HardwareInfo& hw, const AudioBands& audio, const NowPlayingInfo& media,
                                   float cpuPct, float ramPct) {
    if (!visible_ || !ctx_ || !glass_) return;
    ApplyThemeBackdrop(theme, hw);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    const std::wstring fgTitle = QueryForegroundTitle();
    const bool hasMedia = media.valid && !media.title.empty();
    const float desiredCenterDip = cfg.gamingFocusMode ? 245.0f : (hasMedia ? 310.0f : (center_.hovered ? 265.0f : 230.0f));
    centerWidthSpring_.target = desiredCenterDip;

    bool animating = centerWidthSpring_.Step(dt);
    if (osdTimer_ > 0.0f) {
        osdTimer_ -= dt;
        if (osdTimer_ <= 0.0f) osdAlphaSpring_.target = 0.0f;
        animating = true;
    }
    if (osdAlphaSpring_.Step(dt)) animating = true;
    if (osdAlphaSpring_.value <= 0.01f && osd_.hwnd && IsWindowVisible(osd_.hwnd)) {
        ShowWindow(osd_.hwnd, SW_HIDE);
    }

    const bool musicBarsActive = hasMedia && cfg.musicReactive && (audio.bass > 0.02f || audio.mid > 0.02f);
    if (st.wMinute != lastClockMin_ || fgTitle != lastActiveTitle_ || animating || musicBarsActive) {
        needsRedraw_ = true;
        lastClockMin_ = st.wMinute;
        lastActiveTitle_ = fgTitle;
    }

    if (!needsRedraw_) return;
    needsRedraw_ = false;

    const ColorF textMain = theme.darkMode ? ColorF{ 0.96f, 0.98f, 1.0f, 0.95f } : ColorF{ 0.08f, 0.12f, 0.20f, 0.94f };
    const ColorF textSub = theme.darkMode ? ColorF{ 0.80f, 0.88f, 0.98f, 0.78f } : ColorF{ 0.16f, 0.24f, 0.36f, 0.80f };

    // 1. Left Pill: Refractive Orb + "Lequ OS"
    if (left_.hwnd && ctx_->BeginDraw(left_.surf)) {
        float w = static_cast<float>(left_.surf.width) / left_.surf.dpiScale;
        float h = static_cast<float>(left_.surf.height) / left_.surf.dpiScale;
        glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, h * 0.5f, theme, left_.hovered ? 0.6f : 0.1f);
        glass_->DrawLequEmblem(18.0f, h * 0.5f, 9.0f, theme, totalTime);
        glass_->DrawTextStr(L"Lequ OS", { 34.0f, 0.0f, w - 8.0f, h }, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, textMain);
        ctx_->EndDraw(left_.surf, false);
    }

    // 2. Center Dynamic Pill (resizes smoothly on width change)
    if (center_.hwnd) {
        HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(prim, &mi);
        int targetPxW = static_cast<int>(centerWidthSpring_.value * center_.surf.dpiScale);
        if (std::abs(targetPxW - center_.w) >= 2) {
            center_.w = targetPxW;
            center_.x = mi.rcMonitor.left + ((mi.rcMonitor.right - mi.rcMonitor.left) - center_.w) / 2;
            SetWindowPos(center_.hwnd, HWND_TOPMOST, center_.x, center_.y, center_.w, center_.h, SWP_NOACTIVATE);
            D3DContext::ApplyNativeGlassBackdrop(center_.hwnd, center_.h / 2, theme.darkMode, true, hw.isWindows11);
            ctx_->ResizeCompSurface(center_.surf, center_.w, center_.h, center_.surf.dpiScale);
        }

        if (ctx_->BeginDraw(center_.surf)) {
            float w = static_cast<float>(center_.surf.width) / center_.surf.dpiScale;
            float h = static_cast<float>(center_.surf.height) / center_.surf.dpiScale;
            glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, h * 0.5f, theme, center_.hovered ? 0.55f : 0.08f);

            if (cfg.gamingFocusMode) {
                wchar_t buf[96];
                std::swprintf(buf, 96, L"Focus Mode  •  CPU %.0f%%  •  RAM %.0f%%", cpuPct, ramPct);
                glass_->DrawTextStr(buf, { 12.0f, 0.0f, w - 12.0f, h }, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                    theme.accentGlow, DWRITE_TEXT_ALIGNMENT_CENTER);
            } else if (hasMedia) {
                // Live 4-bar equalizer
                auto* dc = ctx_->D2DContext();
                ComPtr<ID2D1SolidColorBrush> barBr;
                dc->CreateSolidColorBrush(GlassRenderer::ToD2D(theme.accentGlow, 0.95f), &barBr);
                const float levels[4] = {
                    0.25f + audio.bass * 0.75f,
                    0.30f + audio.mid * 0.70f,
                    0.20f + audio.high * 0.80f,
                    0.28f + (audio.bass + audio.high) * 0.36f
                };
                if (barBr) {
                    for (int i = 0; i < 4; ++i) {
                        float bh = 4.0f + levels[i] * 12.0f;
                        float bx = 14.0f + i * 5.0f;
                        dc->FillRoundedRectangle(D2D1::RoundedRect({ bx, (h - bh) * 0.5f, bx + 3.0f, (h + bh) * 0.5f }, 1.5f, 1.5f), barBr.Get());
                    }
                }
                std::wstring label = (media.isPlaying ? L"❚❚ " : L"▶ ") + media.title;
                glass_->DrawTextStr(label, { 38.0f, 0.0f, w - 14.0f, h }, 12.5f, DWRITE_FONT_WEIGHT_MEDIUM,
                                    textMain, DWRITE_TEXT_ALIGNMENT_CENTER);
            } else {
                glass_->DrawTextStr(fgTitle, { 14.0f, 0.0f, w - 14.0f, h }, 12.5f, DWRITE_FONT_WEIGHT_MEDIUM,
                                    textMain, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            ctx_->EndDraw(center_.surf, false);
        }
    }

    // 3. Right Status Pill: Launchpad | Search | Control Center | Clock
    if (right_.hwnd && ctx_->BeginDraw(right_.surf)) {
        float w = static_cast<float>(right_.surf.width) / right_.surf.dpiScale;
        float h = static_cast<float>(right_.surf.height) / right_.surf.dpiScale;
        glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, h * 0.5f, theme, right_.hovered ? 0.5f : 0.08f);

        glass_->DrawTextStr(L"⊞", { 10.0f, 0.0f, 38.0f, h }, 14.0f, DWRITE_FONT_WEIGHT_MEDIUM, textSub, DWRITE_TEXT_ALIGNMENT_CENTER);
        glass_->DrawTextStr(L"⌕", { 42.0f, 0.0f, 74.0f, h }, 15.0f, DWRITE_FONT_WEIGHT_MEDIUM, textSub, DWRITE_TEXT_ALIGNMENT_CENTER);
        glass_->DrawTextStr(L"⚙", { 76.0f, 0.0f, 106.0f, h }, 14.0f, DWRITE_FONT_WEIGHT_MEDIUM, textSub, DWRITE_TEXT_ALIGNMENT_CENTER);

        wchar_t timeBuf[64];
        const wchar_t* days[] = { L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat" };
        int h12 = st.wHour % 12;
        if (h12 == 0) h12 = 12;
        std::swprintf(timeBuf, 64, L"%s %d:%02d %s", days[st.wDayOfWeek % 7], h12, st.wMinute, (st.wHour >= 12) ? L"PM" : L"AM");
        glass_->DrawTextStr(timeBuf, { 110.0f, 0.0f, w - 12.0f, h }, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            textMain, DWRITE_TEXT_ALIGNMENT_CENTER);
        ctx_->EndDraw(right_.surf, false);
    }

    // 4. Liquid Glass OSD Toast (Volume / Brightness / Mode)
    if (osd_.hwnd && osdAlphaSpring_.value > 0.01f && ctx_->BeginDraw(osd_.surf)) {
        float w = static_cast<float>(osd_.surf.width) / osd_.surf.dpiScale;
        float h = static_cast<float>(osd_.surf.height) / osd_.surf.dpiScale;
        float a = osdAlphaSpring_.value;
        glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, 20.0f, theme, 0.35f, a);
        glass_->DrawTextStr(osdTitle_, { 16.0f, 10.0f, w - 16.0f, 34.0f }, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            { textMain.r, textMain.g, textMain.b, textMain.a * a }, DWRITE_TEXT_ALIGNMENT_CENTER);

        auto* dc = ctx_->D2DContext();
        D2D1_RECT_F tr{ 22.0f, 40.0f, w - 22.0f, 48.0f };
        ComPtr<ID2D1SolidColorBrush> trBr, fgBr;
        dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.18f * a), &trBr);
        dc->CreateSolidColorBrush(GlassRenderer::ToD2D(theme.accentGlow, 0.95f * a), &fgBr);
        if (trBr) dc->FillRoundedRectangle(D2D1::RoundedRect(tr, 4.0f, 4.0f), trBr.Get());
        if (fgBr) {
            float fw = std::max(8.0f, (tr.right - tr.left) * osdProgress_);
            dc->FillRoundedRectangle(D2D1::RoundedRect({ tr.left, tr.top, tr.left + fw, tr.bottom }, 4.0f, 4.0f), fgBr.Get());
        }
        ctx_->EndDraw(osd_.surf, false);
    }

    if (ctx_->DCompDevice()) ctx_->DCompDevice()->Commit();
}

} // namespace lequ
