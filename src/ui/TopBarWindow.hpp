#pragma once
#include "../core/Types.hpp"
#include "../core/HardwareProfiler.hpp"
#include "../core/AudioEngine.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/GlassRenderer.hpp"
#include <functional>
#include <string>

namespace lequ {

struct TopBarCallbacks {
    std::function<void()> onOpenStudio;
    std::function<void()> onToggleControlCenter;
    std::function<void()> onToggleSpotlight;
    std::function<void()> onToggleLaunchpad;
    std::function<void()> onMediaPlayPause;
    std::function<void()> onOpenFinder;
    std::function<void()> onOpenClipboard;
    std::function<void()> onOpenZen;
    std::function<void()> onSnapCenter;
};

class TopBarWindow {
public:
    bool Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, const HardwareInfo& hw, TopBarCallbacks cb);
    void Shutdown();

    void UpdateAndRender(float dt, float totalTime, const AppConfig& cfg, const ThemePreset& theme,
                         const HardwareInfo& hw, const AudioBands& audio, const NowPlayingInfo& media,
                         float cpuPct, float ramPct);

    // Sleek centered Liquid Glass Volume / Brightness / Mode OSD toast
    void ShowOsdToast(const std::wstring& title, float progress01);

    void SetVisible(bool visible);
    bool IsVisible() const { return visible_; }
    bool IsAnimating() const { return osdAlphaSpring_.IsMoving() || osdTimer_ > 0.0f; }

private:
    static LRESULT CALLBACK BarWndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK OsdWndProc(HWND, UINT, WPARAM, LPARAM);
    void HandleBarClick(int dipX);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;
    HardwareInfo hw_{};
    TopBarCallbacks cb_{};

    HWND barHwnd_ = nullptr;
    CompSurface barSurf_{};
    int barX_ = 0, barY_ = 0, barW_ = 1920, barH_ = 34;
    int hoverDipX_ = -1;

    HWND osdHwnd_ = nullptr;
    CompSurface osdSurf_{};
    SpringFloat osdAlphaSpring_{ 0.0f, 0.0f, 0.0f, 260.0f, 26.0f };
    std::wstring osdTitle_;
    float osdProgress_ = 0.0f;
    float osdTimer_ = 0.0f;

    bool visible_ = true;
    bool lastDarkMode_ = false;
    bool needsRedraw_ = true;
    int lastClockMin_ = -1;
    HWND lastFgHwnd_ = nullptr;
    std::wstring lastActiveApp_ = L"Finder";
    bool hasMediaCached_ = false;

    static TopBarWindow* s_inst_;
};

} // namespace lequ
