#include "WindowSnapper.hpp"
#include <dwmapi.h>
#include <algorithm>

namespace lequ {

namespace {
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

bool IsUserAppWindow(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId()) return false;
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    LONG exStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) || !(style & WS_THICKFRAME)) return false;
    wchar_t cls[64]{};
    GetClassNameW(hwnd, cls, 64);
    if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 || wcscmp(cls, L"Shell_TrayWnd") == 0) return false;
    return true;
}
} // namespace

LRESULT CALLBACK WindowSnapper::PreviewWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        HBRUSH br = CreateSolidBrush(RGB(115, 195, 255));
        FillRect(hdc, &rc, br);
        DeleteObject(br);
        FrameRect(hdc, &rc, reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK WindowSnapper::DimWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        HBRUSH br = CreateSolidBrush(RGB(6, 10, 18));
        FillRect(hdc, &rc, br);
        DeleteObject(br);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void WindowSnapper::Init(HINSTANCE hInst) {
    hInst_ = hInst;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst;
    wc.lpfnWndProc = PreviewWndProc;
    wc.lpszClassName = L"LequSnapPreviewClass";
    RegisterClassExW(&wc);

    WNDCLASSEXW wc2{};
    wc2.cbSize = sizeof(wc2);
    wc2.hInstance = hInst;
    wc2.lpfnWndProc = DimWndProc;
    wc2.lpszClassName = L"LequFocusDimClass";
    RegisterClassExW(&wc2);

    previewHwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
        L"LequSnapPreviewClass", L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, hInst, nullptr);
    if (previewHwnd_) {
        SetLayeredWindowAttributes(previewHwnd_, 0, 95, LWA_ALPHA);
        DWORD round = 2;
        DwmSetWindowAttribute(previewHwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof(round));
    }

    dimHwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
        L"LequFocusDimClass", L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, hInst, nullptr);
    if (dimHwnd_) {
        SetLayeredWindowAttributes(dimHwnd_, 0, 72, LWA_ALPHA);
    }
}

void WindowSnapper::Shutdown() {
    if (previewHwnd_) { DestroyWindow(previewHwnd_); previewHwnd_ = nullptr; }
    if (dimHwnd_) { DestroyWindow(dimHwnd_); dimHwnd_ = nullptr; }
}

RECT WindowSnapper::ComputeZoneRect(HMONITOR mon, SnapZone zone, bool topBarVisible, bool dockVisible) const {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    RECT work = mi.rcWork;
    const int pad = 12;
    if (topBarVisible) work.top = std::max(work.top, mi.rcMonitor.top + 48);
    if (dockVisible) work.bottom = std::min(work.bottom, mi.rcMonitor.bottom - 88);

    const int w = work.right - work.left;
    const int h = work.bottom - work.top;

    switch (zone) {
        case SnapZone::LeftHalf:
            return { work.left + pad, work.top + pad, work.left + w / 2 - pad / 2, work.bottom - pad };
        case SnapZone::RightHalf:
            return { work.left + w / 2 + pad / 2, work.top + pad, work.right - pad, work.bottom - pad };
        case SnapZone::Maximize:
            return { work.left + pad, work.top + pad, work.right - pad, work.bottom - pad };
        case SnapZone::CenterFocus:
            return { work.left + w / 8, work.top + h / 12, work.right - w / 8, work.bottom - h / 12 };
        case SnapZone::LeftThird:
            return { work.left + pad, work.top + pad, work.left + w / 3 - pad / 2, work.bottom - pad };
        case SnapZone::MiddleThird:
            return { work.left + w / 3 + pad / 2, work.top + pad, work.left + (2 * w) / 3 - pad / 2, work.bottom - pad };
        case SnapZone::RightThird:
            return { work.left + (2 * w) / 3 + pad / 2, work.top + pad, work.right - pad, work.bottom - pad };
        default:
            return work;
    }
}

void WindowSnapper::ShowSnapPreview(const RECT& rc, const ThemePreset&) {
    if (!previewHwnd_) return;
    SetWindowPos(previewHwnd_, HWND_TOPMOST, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(previewHwnd_, nullptr, FALSE);
}

void WindowSnapper::HideSnapPreview() {
    if (previewHwnd_ && IsWindowVisible(previewHwnd_)) {
        ShowWindow(previewHwnd_, SW_HIDE);
    }
}

void WindowSnapper::SnapForegroundWindow(SnapZone zone, bool topBarVisible, bool dockVisible) {
    HWND fg = GetForegroundWindow();
    if (!IsUserAppWindow(fg)) return;
    if (IsZoomed(fg)) ShowWindow(fg, SW_RESTORE);
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    RECT rc = ComputeZoneRect(mon, zone, topBarVisible, dockVisible);
    SetWindowPos(fg, nullptr, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

void WindowSnapper::SetFocusDimming(bool enabled, const ThemePreset&) {
    if (!dimHwnd_) return;
    if (!enabled) {
        if (IsWindowVisible(dimHwnd_)) ShowWindow(dimHwnd_, SW_HIDE);
        return;
    }
    HWND fg = GetForegroundWindow();
    if (!IsUserAppWindow(fg)) {
        if (IsWindowVisible(dimHwnd_)) ShowWindow(dimHwnd_, SW_HIDE);
        return;
    }
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    SetWindowPos(dimHwnd_, fg, mi.rcMonitor.left, mi.rcMonitor.top,
                 mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // Keep dim sheet directly behind active window
    SetWindowPos(fg, dimHwnd_, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void WindowSnapper::Update(const AppConfig& cfg, const ThemePreset& theme, bool topBarVisible, bool dockVisible) {
    if (cfg.focusDimming && !cfg.gamingFocusMode) {
        SetFocusDimming(true, theme);
    } else if (dimHwnd_ && IsWindowVisible(dimHwnd_)) {
        ShowWindow(dimHwnd_, SW_HIDE);
    }

    // Fast path: do nothing unless Shift is held or a drag snap was active
    const bool shiftHeld = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    if (!shiftHeld && pendingDragZone_ == SnapZone::None && !wasLeftDown_) return;

    const bool leftDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;

    if (leftDown && shiftHeld) {
        HWND fg = GetForegroundWindow();
        if (IsUserAppWindow(fg)) {
            POINT pt{};
            GetCursorPos(&pt);
            HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            GetMonitorInfoW(mon, &mi);

            SnapZone zone = SnapZone::None;
            if (pt.x <= mi.rcMonitor.left + 22) zone = SnapZone::LeftHalf;
            else if (pt.x >= mi.rcMonitor.right - 22) zone = SnapZone::RightHalf;
            else if (pt.y <= mi.rcMonitor.top + 22) zone = SnapZone::Maximize;
            else if (pt.y >= mi.rcMonitor.bottom - 22) zone = SnapZone::CenterFocus;

            if (zone != SnapZone::None) {
                trackedDragHwnd_ = fg;
                pendingDragZone_ = zone;
                pendingDragRect_ = ComputeZoneRect(mon, zone, topBarVisible, dockVisible);
                ShowSnapPreview(pendingDragRect_, theme);
            } else {
                pendingDragZone_ = SnapZone::None;
                HideSnapPreview();
            }
        }
    } else if (wasLeftDown_ && !leftDown && pendingDragZone_ != SnapZone::None) {
        HideSnapPreview();
        if (IsUserAppWindow(trackedDragHwnd_)) {
            if (IsZoomed(trackedDragHwnd_)) ShowWindow(trackedDragHwnd_, SW_RESTORE);
            SetWindowPos(trackedDragHwnd_, nullptr, pendingDragRect_.left, pendingDragRect_.top,
                         pendingDragRect_.right - pendingDragRect_.left,
                         pendingDragRect_.bottom - pendingDragRect_.top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        pendingDragZone_ = SnapZone::None;
        trackedDragHwnd_ = nullptr;
    } else if (!leftDown) {
        pendingDragZone_ = SnapZone::None;
        HideSnapPreview();
    }

    wasLeftDown_ = leftDown;
}

} // namespace lequ
