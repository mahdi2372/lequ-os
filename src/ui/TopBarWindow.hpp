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

private:
    struct PillWindow {
        HWND hwnd = nullptr;
        CompSurface surf{};
        int x = 0, y = 0, w = 120, h = 34;
        bool hovered = false;
    };

    static LRESULT CALLBACK LeftWndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK CenterWndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK RightWndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK OsdWndProc(HWND, UINT, WPARAM, LPARAM);

    bool CreatePill(PillWindow& pw, const wchar_t* cls, WNDPROC proc, int x, int y, int w, int h, const HardwareInfo& hw, bool dark);
    void ApplyThemeBackdrop(const ThemePreset& theme, const HardwareInfo& hw);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;
    HardwareInfo hw_{};
    TopBarCallbacks cb_{};

    PillWindow left_;
    PillWindow center_;
    PillWindow right_;
    PillWindow osd_;

    SpringFloat centerWidthSpring_{ 230.0f, 230.0f, 0.0f, 240.0f, 22.0f };
    SpringFloat osdAlphaSpring_{ 0.0f, 0.0f, 0.0f, 260.0f, 26.0f };
    std::wstring osdTitle_;
    float osdProgress_ = 0.0f;
    float osdTimer_ = 0.0f;

    bool visible_ = true;
    bool lastDarkMode_ = false;
    bool needsRedraw_ = true;
    int lastClockMin_ = -1;
    std::wstring lastActiveTitle_;
    static TopBarWindow* s_inst_;
};

} // namespace lequ
