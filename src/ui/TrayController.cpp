#include "TrayController.hpp"
#include "../core/ThemeBackup.hpp"
#include <shellapi.h>

namespace lequ {

TrayController* TrayController::s_inst_ = nullptr;

namespace {
enum MenuCmds {
    IDM_STUDIO = 1001,
    IDM_CC = 1002,
    IDM_SPOTLIGHT = 1003,
    IDM_LAUNCHPAD = 1004,
    IDM_ZEN = 1005,
    IDM_FOCUS = 1006,
    IDM_RESTORE_EXIT = 1007
};
} // namespace

LRESULT CALLBACK TrayController::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    if (self->taskbarCreatedMsg_ != 0 && msg == self->taskbarCreatedMsg_) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd;
        nid.uID = 1;
        nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid.uCallbackMessage = WM_LEQU_TRAYICON;
        nid.hIcon = LoadIconW(self->hInst_, MAKEINTRESOURCEW(101));
        if (!nid.hIcon) nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wcscpy_s(nid.szTip, L"Lequ OS — Liquid Glass");
        self->iconAdded_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;

        if (self->cb_.onExplorerRestarted) self->cb_.onExplorerRestarted();
        return 0;
    }

    switch (msg) {
        case WM_LEQU_TRAYICON:
            if (lp == WM_LBUTTONUP || lp == WM_LBUTTONDBLCLK) {
                if (self->cb_.onOpenStudio) self->cb_.onOpenStudio();
            } else if (lp == WM_RBUTTONUP) {
                self->ShowContextMenu();
            }
            return 0;
        case WM_LEQU_SHOW_STUDIO:
            if (self->cb_.onOpenStudio) self->cb_.onOpenStudio();
            return 0;
        case WM_LEQU_RESTORE_EXIT:
            if (self->cb_.onRestoreAndExit) self->cb_.onRestoreAndExit();
            return 0;
        case WM_HOTKEY:
            if (self->cb_.onHotkey) self->cb_.onHotkey(static_cast<int>(wp));
            return 0;
        case WM_CLIPBOARDUPDATE:
            if (self->cb_.onClipboardChanged) self->cb_.onClipboardChanged();
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDM_STUDIO: if (self->cb_.onOpenStudio) self->cb_.onOpenStudio(); break;
                case IDM_CC: if (self->cb_.onToggleControlCenter) self->cb_.onToggleControlCenter(); break;
                case IDM_SPOTLIGHT: if (self->cb_.onOpenSpotlight) self->cb_.onOpenSpotlight(); break;
                case IDM_LAUNCHPAD: if (self->cb_.onToggleLaunchpad) self->cb_.onToggleLaunchpad(); break;
                case IDM_ZEN: if (self->cb_.onOpenZen) self->cb_.onOpenZen(); break;
                case IDM_FOCUS: if (self->cb_.onToggleFocusMode) self->cb_.onToggleFocusMode(); break;
                case IDM_RESTORE_EXIT: if (self->cb_.onRestoreAndExit) self->cb_.onRestoreAndExit(); break;
            }
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_ENDSESSION:
            if (wp) SetActiveSessionFlag(false);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool TrayController::Create(HINSTANCE hInst, TrayCallbacks cb) {
    hInst_ = hInst;
    cb_ = std::move(cb);
    s_inst_ = this;
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst_;
    wc.lpfnWndProc = WndProc;
    wc.lpszClassName = L"LequTrayMsgWindow";
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(0, L"LequTrayMsgWindow", L"LequOS_TrayHost", 0,
                            0, 0, 0, 0, HWND_MESSAGE, nullptr, hInst_, nullptr);
    if (!hwnd_) return false;

    AddClipboardFormatListener(hwnd_);

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_LEQU_TRAYICON;
    nid.hIcon = LoadIconW(hInst_, MAKEINTRESOURCEW(101));
    if (!nid.hIcon) nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"Lequ OS — Liquid Glass");
    iconAdded_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;

    // Register global shortcuts
    RegisterHotKey(hwnd_, 1, MOD_ALT | MOD_NOREPEAT, VK_SPACE);          // Alt+Space -> Spotlight
    RegisterHotKey(hwnd_, 2, MOD_WIN | MOD_ALT | MOD_NOREPEAT, 'L');    // Win+Alt+L -> Launchpad
    RegisterHotKey(hwnd_, 3, MOD_WIN | MOD_ALT | MOD_NOREPEAT, 'Z');    // Win+Alt+Z -> Zen Lock
    RegisterHotKey(hwnd_, 4, MOD_WIN | MOD_ALT | MOD_NOREPEAT, 'V');    // Win+Alt+V -> Clipboard
    RegisterHotKey(hwnd_, 5, MOD_WIN | MOD_ALT | MOD_NOREPEAT, VK_TAB); // Win+Alt+Tab -> Glass Switcher
    RegisterHotKey(hwnd_, 6, MOD_WIN | MOD_ALT | MOD_NOREPEAT, VK_LEFT);
    RegisterHotKey(hwnd_, 7, MOD_WIN | MOD_ALT | MOD_NOREPEAT, VK_RIGHT);
    RegisterHotKey(hwnd_, 8, MOD_WIN | MOD_ALT | MOD_NOREPEAT, VK_UP);
    RegisterHotKey(hwnd_, 9, MOD_WIN | MOD_ALT | MOD_NOREPEAT, VK_DOWN);
    return true;
}

void TrayController::Shutdown() {
    if (hwnd_) {
        for (int i = 1; i <= 9; ++i) UnregisterHotKey(hwnd_, i);
        RemoveClipboardFormatListener(hwnd_);
        if (iconAdded_) {
            NOTIFYICONDATAW nid{};
            nid.cbSize = sizeof(nid);
            nid.hWnd = hwnd_;
            nid.uID = 1;
            Shell_NotifyIconW(NIM_DELETE, &nid);
            iconAdded_ = false;
        }
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    s_inst_ = nullptr;
}

void TrayController::ShowContextMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, IDM_STUDIO, L"Open Lequ OS Studio");
    AppendMenuW(menu, MF_STRING, IDM_CC, L"Control Center");
    AppendMenuW(menu, MF_STRING, IDM_SPOTLIGHT, L"Spotlight (Alt+Space)");
    AppendMenuW(menu, MF_STRING, IDM_LAUNCHPAD, L"Fullscreen Launchpad (Win+Alt+L)");
    AppendMenuW(menu, MF_STRING, IDM_ZEN, L"Zen StandBy Clock (Win+Alt+Z)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_FOCUS, L"Toggle Gaming / Focus Mode");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_RESTORE_EXIT, L"Restore Original Windows & Exit");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

} // namespace lequ
