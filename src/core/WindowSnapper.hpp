#pragma once
#include "Types.hpp"
#include <windows.h>

namespace lequ {

enum class SnapZone {
    None = 0,
    LeftHalf,
    RightHalf,
    Maximize,
    CenterFocus,
    LeftThird,
    MiddleThird,
    RightThird
};

class WindowSnapper {
public:
    void Init(HINSTANCE hInst);
    void Shutdown();

    void Update(const AppConfig& cfg, const ThemePreset& theme, bool topBarVisible, bool dockVisible);
    void SnapForegroundWindow(SnapZone zone, bool topBarVisible, bool dockVisible);

    // Focus dimming backdrop behind active foreground window
    void SetFocusDimming(bool enabled, const ThemePreset& theme);

private:
    static LRESULT CALLBACK PreviewWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK DimWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    RECT ComputeZoneRect(HMONITOR mon, SnapZone zone, bool topBarVisible, bool dockVisible) const;
    void ShowSnapPreview(const RECT& rc, const ThemePreset& theme);
    void HideSnapPreview();

    HINSTANCE hInst_ = nullptr;
    HWND previewHwnd_ = nullptr;
    HWND dimHwnd_ = nullptr;
    SnapZone pendingDragZone_ = SnapZone::None;
    RECT pendingDragRect_{};
    HWND trackedDragHwnd_ = nullptr;
    bool wasLeftDown_ = false;
};

} // namespace lequ
