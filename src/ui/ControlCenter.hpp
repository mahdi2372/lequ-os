#pragma once
#include "../core/Types.hpp"
#include "../core/HardwareProfiler.hpp"
#include "../core/AudioEngine.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/GlassRenderer.hpp"
#include <functional>
#include <vector>

namespace lequ {

struct ControlCenterCallbacks {
    std::function<void(const std::wstring& themeId)> onSelectTheme;
    std::function<void(RenderTier tier)> onSelectTier;
    std::function<void()> onToggleFocusMode;
    std::function<void()> onToggleGlassifier;
    std::function<void()> onToggleMusicReactive;
    std::function<void()> onToggleWidgets;
    std::function<void()> onOpenStudio;
    std::function<void()> onRestoreWindows;
};

class ControlCenter {
public:
    bool Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, AudioEngine* audio,
                const HardwareInfo& hw, ControlCenterCallbacks cb);
    void Shutdown();

    void Toggle();
    void Hide();
    bool IsOpen() const { return open_; }

    void UpdateAndRender(float dt, const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void HandleClick(int dipX, int dipY, const AppConfig& cfg);
    void HandleDrag(int dipX, int dipY);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;
    AudioEngine* audio_ = nullptr;
    HardwareInfo hw_{};
    ControlCenterCallbacks cb_{};

    HWND hwnd_ = nullptr;
    CompSurface surf_{};
    bool open_ = false;
    ULONGLONG lastClosedTick_ = 0;
    bool draggingMaster_ = false;
    int draggingAppIdx_ = -1;
    bool needsRedraw_ = true;

    std::vector<AppAudioSessionInfo> appSessions_;
    float sessionRefreshTimer_ = 0.0f;
    AppConfig cachedCfg_{};
    int winW_ = 360;
    int winH_ = 470;
    static ControlCenter* s_inst_;
};

} // namespace lequ
