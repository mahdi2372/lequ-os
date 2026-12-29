#include "TrafficLightsOverlay.hpp"
#include <algorithm>
#include <cstring>

namespace lequ {

TrafficLightsOverlay* TrafficLightsOverlay::s_inst_ = nullptr;

namespace {
bool IsEligibleTarget(HWND fg) {
    if (!fg || !IsWindow(fg) || !IsWindowVisible(fg) || IsIconic(fg)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId()) return false;
    LONG style = GetWindowLongW(fg, GWL_STYLE);
    LONG ex = GetWindowLongW(fg, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) || !(style & WS_CAPTION) || !(style & WS_SYSMENU)) return false;

    wchar_t cls[64]{};
    GetClassNameW(fg, cls, 64);
    if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
        wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0) {
        return false;
    }

    RECT rc{};
    if (!GetWindowRect(fg, &rc)) return false;
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi)) {
        // Hide on exclusive fullscreen apps/games
        if (rc.left <= mi.rcMonitor.left && rc.top <= mi.rcMonitor.top &&
            rc.right >= mi.rcMonitor.right && rc.bottom >= mi.rcMonitor.bottom && !IsZoomed(fg)) {
            return false;
        }
    }
    return (rc.right - rc.left) >= 240 && (rc.bottom - rc.top) >= 120;
}
} // namespace

LRESULT CALLBACK TrafficLightsOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_MOUSEMOVE: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dx = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            int dot = -1;
            if (dx >= 46 && dx < 72) dot = 0;
            else if (dx >= 72 && dx < 98) dot = 1;
            else if (dx >= 98 && dx < 126) dot = 2;
            if (dot != self->hoveredDot_) {
                self->hoveredDot_ = dot;
                self->needsRedraw_ = true;
            }
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            self->hoveredDot_ = -1;
            self->needsRedraw_ = true;
            return 0;
        case WM_LBUTTONUP: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dx = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            self->HandleClick(dx);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool TrafficLightsOverlay::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass) {
    hInst_ = hInst;
    ctx_ = ctx;
    glass_ = glass;
    s_inst_ = this;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst_;
    wc.lpfnWndProc = WndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = L"LequTrafficLightsClass";
    RegisterClassExW(&wc);

    float dpi = D3DContext::GetPrimaryMonitorDpiScale();
    winW_ = static_cast<int>(134 * dpi);
    winH_ = static_cast<int>(28 * dpi);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE,
        L"LequTrafficLightsClass", L"", WS_POPUP,
        0, 0, winW_, winH_, nullptr, nullptr, hInst_, nullptr);
    if (!hwnd_) return false;
    return ctx_->CreateCompSurface(hwnd_, winW_, winH_, surf_);
}

void TrafficLightsOverlay::Shutdown() {
    if (ctx_) ctx_->DestroyCompSurface(surf_);
    if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    s_inst_ = nullptr;
}

void TrafficLightsOverlay::HandleClick(int dipX) {
    HWND tgt = trackedTarget_;
    if (!tgt || !IsWindow(tgt)) return;
    if (dipX >= 46 && dipX < 72) {
        ShowWindow(tgt, SW_MINIMIZE);
    } else if (dipX >= 72 && dipX < 98) {
        ShowWindow(tgt, IsZoomed(tgt) ? SW_RESTORE : SW_MAXIMIZE);
    } else if (dipX >= 98 && dipX < 126) {
        PostMessageW(tgt, WM_CLOSE, 0, 0);
    }
}

void TrafficLightsOverlay::UpdateAndRender(const AppConfig& cfg, const ThemePreset& theme) {
    if (!hwnd_ || !ctx_ || !glass_) return;
    if (!cfg.windowGlassifier || cfg.gamingFocusMode) {
        if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
        return;
    }

    HWND fg = GetForegroundWindow();
    ULONGLONG nowTick = GetTickCount64();
    if (fg != lastCheckedFg_ || (nowTick - lastRecheckTick_ > 600)) {
        lastCheckedFg_ = fg;
        lastRecheckTick_ = nowTick;
        lastCheckedEligible_ = IsEligibleTarget(fg);
    }
    if (!lastCheckedEligible_ || !IsWindow(fg) || IsIconic(fg)) {
        if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
        trackedTarget_ = nullptr;
        return;
    }

    RECT rc{};
    if (!GetWindowRect(fg, &rc)) return;

    float dpi = D3DContext::GetDpiScaleForWindow(fg);
    const int offsetRight = IsZoomed(fg) ? static_cast<int>(10 * dpi) : static_cast<int>(12 * dpi);
    const int offsetTop = IsZoomed(fg) ? static_cast<int>(9 * dpi) : static_cast<int>(7 * dpi);
    const int x = rc.right - winW_ - offsetRight;
    const int y = rc.top + offsetTop;

    if (fg != trackedTarget_ || memcmp(&rc, &lastTargetRect_, sizeof(RECT)) != 0 || !IsWindowVisible(hwnd_)) {
        trackedTarget_ = fg;
        lastTargetRect_ = rc;
        SetWindowPos(hwnd_, HWND_TOPMOST, x, y, winW_, winH_, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        needsRedraw_ = true;
    }

    if (lastDark_ != theme.darkMode) {
        lastDark_ = theme.darkMode;
        needsRedraw_ = true;
    }

    if (!needsRedraw_) return;
    needsRedraw_ = false;

    if (!ctx_->BeginDraw(surf_)) return;

    auto* dc = ctx_->D2DContext();
    float w = static_cast<float>(surf_.width) / surf_.dpiScale;
    float h = static_cast<float>(surf_.height) / surf_.dpiScale;

    // Frosted caption pill masking Windows' stock minimize/maximize/close icons cleanly
    D2D1_RECT_F pill{ 36.0f, 1.0f, w - 1.0f, h - 1.0f };
    glass_->DrawLiquidGlassPanel(pill, (h - 2.0f) * 0.5f, theme, (hoveredDot_ >= 0) ? 0.35f : 0.12f, 0.96f);

    struct DotDef { float cx; D2D1_COLOR_F col; const wchar_t* sym; };
    const DotDef dots[3] = {
        { 58.0f, D2D1::ColorF(1.00f, 0.74f, 0.18f, 0.98f), L"−" }, // Minimize
        { 84.0f, D2D1::ColorF(0.16f, 0.80f, 0.36f, 0.98f), L"+" }, // Zoom / Maximize
        { 110.0f, D2D1::ColorF(1.00f, 0.36f, 0.34f, 0.98f), L"×" } // Close
    };

    for (int i = 0; i < 3; ++i) {
        ComPtr<ID2D1SolidColorBrush> db, rim;
        dc->CreateSolidColorBrush(dots[i].col, &db);
        dc->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.18f), &rim);
        float r = (hoveredDot_ == i) ? 7.4f : 6.6f;
        if (db) dc->FillEllipse(D2D1::Ellipse({ dots[i].cx, h * 0.5f }, r, r), db.Get());
        if (rim) dc->DrawEllipse(D2D1::Ellipse({ dots[i].cx, h * 0.5f }, r, r), rim.Get(), 0.8f);

        if (hoveredDot_ >= 0) {
            glass_->DrawTextStr(dots[i].sym, { dots[i].cx - 7.0f, 0.0f, dots[i].cx + 7.0f, h },
                                10.5f, DWRITE_FONT_WEIGHT_BOLD, { 0.18f, 0.06f, 0.06f, 0.90f },
                                DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }

    ctx_->EndDraw(surf_);
}

} // namespace lequ
