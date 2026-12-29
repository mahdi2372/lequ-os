#include "TopBarWindow.hpp"
#include "../core/WindowGlassifier.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <utility>

namespace lequ {

TopBarWindow* TopBarWindow::s_inst_ = nullptr;

namespace {
std::wstring QueryActiveMacAppName(HWND fg) {
    if (!fg) return L"Finder";
    wchar_t cls[64]{};
    GetClassNameW(fg, cls, 64);
    if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
        wcscmp(cls, L"Shell_TrayWnd") == 0 || wcsncmp(cls, L"Lequ", 4) == 0) {
        return L"Finder";
    }
    std::wstring proc = WindowGlassifier::GetWindowProcessName(fg);
    if (proc == L"explorer.exe") return L"Finder";
    if (proc == L"windowsterminal.exe") return L"Terminal";
    if (proc == L"cmd.exe") return L"Terminal";
    if (proc == L"powershell.exe" || proc == L"pwsh.exe") return L"Terminal";
    if (proc == L"msedge.exe") return L"Safari";
    if (proc == L"chrome.exe") return L"Chrome";
    if (proc == L"code.exe") return L"VS Code";
    if (proc.size() > 4 && proc.substr(proc.size() - 4) == L".exe") proc.resize(proc.size() - 4);
    if (!proc.empty()) {
        proc[0] = static_cast<wchar_t>(std::towupper(proc[0]));
        if (proc.size() > 16) proc = proc.substr(0, 15) + L"…";
        return proc;
    }
    return L"Finder";
}
} // namespace

LRESULT CALLBACK TopBarWindow::BarWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_MOUSEMOVE: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            self->hoverDipX_ = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            self->needsRedraw_ = true;
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            self->hoverDipX_ = -1;
            self->needsRedraw_ = true;
            return 0;
        case WM_LBUTTONUP: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dipX = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            self->HandleBarClick(dipX);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK TopBarWindow::OsdWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool TopBarWindow::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, const HardwareInfo& hw, TopBarCallbacks cb) {
    hInst_ = hInst;
    ctx_ = ctx;
    glass_ = glass;
    hw_ = hw;
    cb_ = std::move(cb);
    s_inst_ = this;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst_;
    wc.lpfnWndProc = BarWndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LequMacMenuBarClass";
    RegisterClassExW(&wc);

    WNDCLASSEXW wcOsd{};
    wcOsd.cbSize = sizeof(wcOsd);
    wcOsd.hInstance = hInst_;
    wcOsd.lpfnWndProc = OsdWndProc;
    wcOsd.lpszClassName = L"LequOsdHudClass";
    RegisterClassExW(&wcOsd);

    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);
    float scale = D3DContext::GetPrimaryMonitorDpiScale();

    barX_ = mi.rcMonitor.left;
    barY_ = mi.rcMonitor.top;
    barW_ = mi.rcMonitor.right - mi.rcMonitor.left;
    barH_ = static_cast<int>(34 * scale);

    barHwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE,
        L"LequMacMenuBarClass", L"Lequ OS Menu Bar", WS_POPUP | WS_VISIBLE,
        barX_, barY_, barW_, barH_, nullptr, nullptr, hInst_, nullptr);
    if (!barHwnd_) return false;
    D3DContext::ApplyNativeGlassBackdrop(barHwnd_, 0, false, true, hw.isWindows11);
    if (!ctx_->CreateCompSurface(barHwnd_, barW_, barH_, barSurf_)) return false;

    const int osdW = static_cast<int>(260 * scale);
    const int osdH = static_cast<int>(64 * scale);
    int ox = mi.rcMonitor.left + (barW_ - osdW) / 2;
    int oy = mi.rcMonitor.bottom - static_cast<int>(175 * scale);
    osdHwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
        L"LequOsdHudClass", L"", WS_POPUP,
        ox, oy, osdW, osdH, nullptr, nullptr, hInst_, nullptr);
    if (osdHwnd_) {
        ctx_->CreateCompSurface(osdHwnd_, osdW, osdH, osdSurf_);
    }

    needsRedraw_ = true;
    return true;
}

void TopBarWindow::Shutdown() {
    if (ctx_) {
        ctx_->DestroyCompSurface(barSurf_);
        ctx_->DestroyCompSurface(osdSurf_);
    }
    if (barHwnd_) { DestroyWindow(barHwnd_); barHwnd_ = nullptr; }
    if (osdHwnd_) { DestroyWindow(osdHwnd_); osdHwnd_ = nullptr; }
    s_inst_ = nullptr;
}

void TopBarWindow::SetVisible(bool visible) {
    visible_ = visible;
    if (barHwnd_) ShowWindow(barHwnd_, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
}

void TopBarWindow::ShowOsdToast(const std::wstring& title, float progress01) {
    osdTitle_ = title;
    osdProgress_ = std::clamp(progress01, 0.0f, 1.0f);
    osdTimer_ = 1.6f;
    osdAlphaSpring_.target = 1.0f;
    if (osdHwnd_) ShowWindow(osdHwnd_, SW_SHOWNOACTIVATE);
    needsRedraw_ = true;
}

void TopBarWindow::HandleBarClick(int dipX) {
    float wDip = static_cast<float>(barW_) / barSurf_.dpiScale;

    // Left Apple/Lequ emblem -> Open Studio
    if (dipX >= 6 && dipX < 105) {
        if (cb_.onOpenStudio) cb_.onOpenStudio();
        return;
    }
    // Menu bar items: Finder(105..185), File(185..228), Edit(228..270), View(270..314), Window(314..372), Help(372..420)
    if (dipX >= 105 && dipX < 228) {
        if (cb_.onOpenFinder) cb_.onOpenFinder();
        return;
    }
    if (dipX >= 228 && dipX < 270) {
        if (cb_.onOpenClipboard) cb_.onOpenClipboard();
        return;
    }
    if (dipX >= 270 && dipX < 314) {
        if (cb_.onToggleLaunchpad) cb_.onToggleLaunchpad();
        return;
    }
    if (dipX >= 314 && dipX < 372) {
        if (cb_.onSnapCenter) cb_.onSnapCenter();
        return;
    }
    if (dipX >= 372 && dipX < 424) {
        if (cb_.onOpenStudio) cb_.onOpenStudio();
        return;
    }

    // Center-right Now Playing pill
    if (hasMediaCached_ && dipX >= wDip * 0.5f - 120.0f && dipX <= wDip * 0.5f + 120.0f) {
        if (cb_.onMediaPlayPause) cb_.onMediaPlayPause();
        return;
    }

    // Right status cluster
    if (dipX >= wDip - 230.0f && dipX < wDip - 196.0f) {
        if (cb_.onToggleSpotlight) cb_.onToggleSpotlight();
        return;
    }
    if (dipX >= wDip - 196.0f) {
        if (cb_.onToggleControlCenter) cb_.onToggleControlCenter();
    }
}

void TopBarWindow::UpdateAndRender(float dt, float totalTime, const AppConfig& cfg, const ThemePreset& theme,
                                   const HardwareInfo& hw, const AudioBands& audio, const NowPlayingInfo& media,
                                   float cpuPct, float ramPct) {
    if (!visible_ || !barHwnd_ || !ctx_ || !glass_) return;

    if (lastDarkMode_ != theme.darkMode) {
        lastDarkMode_ = theme.darkMode;
        D3DContext::ApplyNativeGlassBackdrop(barHwnd_, 0, theme.darkMode, true, hw.isWindows11);
        needsRedraw_ = true;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    HWND curFg = GetForegroundWindow();
    std::wstring activeApp = lastActiveApp_;
    if (curFg != lastFgHwnd_) {
        lastFgHwnd_ = curFg;
        activeApp = QueryActiveMacAppName(curFg);
    }
    hasMediaCached_ = media.valid && !media.title.empty();

    if (osdTimer_ > 0.0f) {
        osdTimer_ -= dt;
        if (osdTimer_ <= 0.0f) osdAlphaSpring_.target = 0.0f;
        needsRedraw_ = true;
    }
    if (osdAlphaSpring_.Step(dt)) needsRedraw_ = true;
    if (osdAlphaSpring_.value <= 0.01f && osdHwnd_ && IsWindowVisible(osdHwnd_)) {
        ShowWindow(osdHwnd_, SW_HIDE);
    }

    const bool musicBarsActive = hasMediaCached_ && cfg.musicReactive && (audio.bass > 0.02f || audio.mid > 0.02f);
    if (st.wMinute != lastClockMin_ || activeApp != lastActiveApp_ || musicBarsActive) {
        needsRedraw_ = true;
        lastClockMin_ = st.wMinute;
        lastActiveApp_ = activeApp;
    }

    if (!needsRedraw_) return;
    needsRedraw_ = false;

    const ColorF textMain = theme.darkMode ? ColorF{ 0.96f, 0.98f, 1.0f, 0.96f } : ColorF{ 0.06f, 0.09f, 0.16f, 0.94f };
    const ColorF textMenu = theme.darkMode ? ColorF{ 0.88f, 0.93f, 0.99f, 0.88f } : ColorF{ 0.08f, 0.12f, 0.22f, 0.86f };

    // 1. Full-width macOS Frosted Menu Bar
    if (ctx_->BeginDraw(barSurf_)) {
        auto* dc = ctx_->D2DContext();
        float w = static_cast<float>(barSurf_.width) / barSurf_.dpiScale;
        float h = static_cast<float>(barSurf_.height) / barSurf_.dpiScale;

        // Subtle translucent wash + bottom specular hairline
        ColorF wash = theme.darkMode ? ColorF{ 0.06f, 0.08f, 0.14f, 0.64f } : ColorF{ 0.94f, 0.97f, 1.00f, 0.56f };
        ComPtr<ID2D1SolidColorBrush> barBr, lineBr, hoverBr;
        dc->CreateSolidColorBrush(GlassRenderer::ToD2D(wash), &barBr);
        dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, theme.darkMode ? 0.16f : 0.42f), &lineBr);
        dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, theme.darkMode ? 0.16f : 0.36f), &hoverBr);
        if (barBr) dc->FillRectangle({ 0, 0, w, h }, barBr.Get());
        if (lineBr) dc->DrawLine({ 0, h - 0.5f }, { w, h - 0.5f }, lineBr.Get(), 1.0f);

        // Hover pill highlight under menu item
        auto drawHover = [&](float x0, float x1) {
            if (hoverDipX_ >= x0 && hoverDipX_ < x1 && hoverBr) {
                dc->FillRoundedRectangle(D2D1::RoundedRect({ x0, 4.0f, x1, h - 4.0f }, 6.0f, 6.0f), hoverBr.Get());
            }
        };

        drawHover(8, 102);
        glass_->DrawLequEmblem(22.0f, h * 0.5f, 8.5f, theme, totalTime);
        glass_->DrawTextStr(L"Lequ OS", { 36.0f, 0.0f, 102.0f, h }, 13.0f, DWRITE_FONT_WEIGHT_BOLD, textMain);

        drawHover(105, 185);
        glass_->DrawTextStr(activeApp, { 110.0f, 0.0f, 184.0f, h }, 13.0f, DWRITE_FONT_WEIGHT_BOLD, textMain);

        const std::pair<const wchar_t*, std::pair<float, float>> menus[] = {
            { L"File", { 186.0f, 226.0f } },
            { L"Edit", { 228.0f, 268.0f } },
            { L"View", { 270.0f, 314.0f } },
            { L"Window", { 316.0f, 372.0f } },
            { L"Help", { 374.0f, 418.0f } }
        };
        for (const auto& m : menus) {
            drawHover(m.second.first, m.second.second);
            glass_->DrawTextStr(m.first, { m.second.first, 0.0f, m.second.second, h }, 12.8f,
                                DWRITE_FONT_WEIGHT_MEDIUM, textMenu, DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        // Center Now Playing / Focus Mode Mini Pill
        if (cfg.gamingFocusMode) {
            wchar_t fBuf[64];
            std::swprintf(fBuf, 64, L"Focus  •  CPU %.0f%%  RAM %.0f%%", cpuPct, ramPct);
            D2D1_RECT_F pill{ w * 0.5f - 105.0f, 4.0f, w * 0.5f + 105.0f, h - 4.0f };
            glass_->DrawLiquidGlassPanel(pill, 12.0f, theme, 0.2f);
            glass_->DrawTextStr(fBuf, pill, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme.accentGlow, DWRITE_TEXT_ALIGNMENT_CENTER);
        } else if (hasMediaCached_) {
            D2D1_RECT_F pill{ w * 0.5f - 115.0f, 4.0f, w * 0.5f + 115.0f, h - 4.0f };
            glass_->DrawLiquidGlassPanel(pill, 12.0f, theme, 0.2f);
            ComPtr<ID2D1SolidColorBrush> bBr;
            dc->CreateSolidColorBrush(GlassRenderer::ToD2D(theme.accentGlow, 0.95f), &bBr);
            const float lv[3] = { 0.3f + audio.bass * 0.7f, 0.25f + audio.mid * 0.75f, 0.3f + audio.high * 0.7f };
            if (bBr) {
                for (int i = 0; i < 3; ++i) {
                    float bh = 4.0f + lv[i] * 10.0f;
                    float bx = pill.left + 12.0f + i * 4.5f;
                    dc->FillRoundedRectangle(D2D1::RoundedRect({ bx, (h - bh) * 0.5f, bx + 2.5f, (h + bh) * 0.5f }, 1.2f, 1.2f), bBr.Get());
                }
            }
            std::wstring label = (media.isPlaying ? L"❚❚ " : L"▶ ") + media.title;
            glass_->DrawTextStr(label, { pill.left + 28.0f, pill.top, pill.right - 10.0f, pill.bottom },
                                11.5f, DWRITE_FONT_WEIGHT_MEDIUM, textMain, DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        // Right Status Cluster: Battery, Wi-Fi, Spotlight Search, Control Center, Clock
        SYSTEM_POWER_STATUS sps{};
        float batPct = 1.0f;
        bool charging = true;
        if (GetSystemPowerStatus(&sps) && sps.BatteryLifePercent <= 100) {
            batPct = static_cast<float>(sps.BatteryLifePercent) / 100.0f;
            charging = (sps.ACLineStatus == 1);
        }

        drawHover(w - 294.0f, w - 262.0f);
        glass_->DrawMenuBarIcon({ w - 294.0f, 4.0f, w - 262.0f, h - 4.0f }, MenuBarIconKind::Wifi, textMain);

        drawHover(w - 262.0f, w - 228.0f);
        glass_->DrawMenuBarIcon({ w - 262.0f, 4.0f, w - 228.0f, h - 4.0f }, MenuBarIconKind::Battery, textMain, batPct, charging);

        drawHover(w - 228.0f, w - 196.0f);
        glass_->DrawMenuBarIcon({ w - 228.0f, 4.0f, w - 196.0f, h - 4.0f }, MenuBarIconKind::Search, textMain);

        drawHover(w - 196.0f, w - 164.0f);
        glass_->DrawMenuBarIcon({ w - 196.0f, 4.0f, w - 164.0f, h - 4.0f }, MenuBarIconKind::ControlCenter, textMain);

        drawHover(w - 162.0f, w - 8.0f);
        wchar_t timeBuf[64];
        const wchar_t* days[] = { L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat" };
        const wchar_t* months[] = { L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec" };
        int h12 = st.wHour % 12;
        if (h12 == 0) h12 = 12;
        std::swprintf(timeBuf, 64, L"%s %s %d  %d:%02d %s",
                      days[st.wDayOfWeek % 7], months[(st.wMonth - 1) % 12], st.wDay,
                      h12, st.wMinute, (st.wHour >= 12) ? L"PM" : L"AM");
        glass_->DrawTextStr(timeBuf, { w - 160.0f, 0.0f, w - 12.0f, h }, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            textMain, DWRITE_TEXT_ALIGNMENT_TRAILING);

        ctx_->EndDraw(barSurf_, false);
    }

    // 2. Centered Liquid Glass OSD Toast
    if (osdHwnd_ && osdAlphaSpring_.value > 0.01f && ctx_->BeginDraw(osdSurf_)) {
        float w = static_cast<float>(osdSurf_.width) / osdSurf_.dpiScale;
        float h = static_cast<float>(osdSurf_.height) / osdSurf_.dpiScale;
        float a = osdAlphaSpring_.value;
        glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, 18.0f, theme, 0.35f, a);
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
        ctx_->EndDraw(osdSurf_, false);
    }

    if (ctx_->DCompDevice()) ctx_->DCompDevice()->Commit();
}

} // namespace lequ
