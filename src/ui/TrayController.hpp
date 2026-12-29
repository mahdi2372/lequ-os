#pragma once
#include <windows.h>
#include <functional>

namespace lequ {

constexpr UINT WM_LEQU_TRAYICON = WM_APP + 101;
constexpr UINT WM_LEQU_SHOW_STUDIO = WM_APP + 102;
constexpr UINT WM_LEQU_RESTORE_EXIT = WM_APP + 103;

struct TrayCallbacks {
    std::function<void()> onOpenStudio;
    std::function<void()> onToggleControlCenter;
    std::function<void()> onOpenSpotlight;
    std::function<void()> onToggleLaunchpad;
    std::function<void()> onOpenZen;
    std::function<void()> onToggleFocusMode;
    std::function<void()> onRestoreAndExit;
    std::function<void()> onExplorerRestarted;
    std::function<void()> onClipboardChanged;
    std::function<void(int id)> onHotkey;
};

class TrayController {
public:
    bool Create(HINSTANCE hInst, TrayCallbacks cb);
    void Shutdown();
    HWND MessageHwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void ShowContextMenu();

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    TrayCallbacks cb_{};
    UINT taskbarCreatedMsg_ = 0;
    bool iconAdded_ = false;
    static TrayController* s_inst_;
};

} // namespace lequ
