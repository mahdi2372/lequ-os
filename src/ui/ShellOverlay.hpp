#pragma once
#include "../core/Types.hpp"
#include "../core/HardwareProfiler.hpp"
#include "../core/SpotlightIndex.hpp"
#include "../core/AudioEngine.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/GlassRenderer.hpp"
#include <dwmapi.h>
#include <functional>
#include <vector>

namespace lequ {

enum class ShellMode {
    Closed = 0,
    Launchpad,
    ZenLock,
    AltTabSwitcher
};

class ShellOverlay {
public:
    bool Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, SpotlightIndex* index,
                const HardwareInfo& hw, std::function<void(const std::wstring& path)> onLaunchApp);
    void Shutdown();

    void OpenLaunchpad();
    void OpenZenLock();
    void OpenOrCycleAltTab();
    void Close();
    ShellMode Mode() const { return mode_; }

    void UpdateAndRender(float dt, float totalTime, const AppConfig& cfg, const ThemePreset& theme,
                         const HardwareInfo& hw, const NowPlayingInfo& media);

private:
    struct SwitcherWin {
        HWND target = nullptr;
        std::wstring title;
        HTHUMBNAIL thumb = nullptr;
        RECT thumbDst{};
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void ClearThumbnails();
    void PopulateAltTabWindows();
    void HandleClick(int dipX, int dipY);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;
    SpotlightIndex* index_ = nullptr;
    HardwareInfo hw_{};
    std::function<void(const std::wstring&)> onLaunchApp_;

    HWND hwnd_ = nullptr;
    CompSurface surf_{};
    ShellMode mode_ = ShellMode::Closed;
    SpringFloat alphaSpring_{ 0.0f, 0.0f, 0.0f, 240.0f, 24.0f };

    std::vector<SpotlightEntry> gridApps_;
    std::vector<SwitcherWin> switcherWins_;
    int switchSel_ = 0;
    int hoverGridIdx_ = -1;
    bool needsRedraw_ = true;

    int winW_ = 1920;
    int winH_ = 1080;
    static ShellOverlay* s_inst_;
};

} // namespace lequ
