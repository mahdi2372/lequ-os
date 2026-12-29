#pragma once
#include "../core/Types.hpp"
#include "../core/HardwareProfiler.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/GlassRenderer.hpp"
#include <functional>
#include <string>

namespace lequ {

struct StudioCallbacks {
    std::function<void()> onConfigChanged;
    std::function<void()> onLiveThemePreview;
    std::function<void()> onRunBenchmark;
    std::function<void()> onSyncWallpaper;
    std::function<void(bool enable)> onToggleZeroFlash;
    std::function<void()> onExportPreset;
    std::function<void()> onRestoreAndExit;
};

class StudioWindow {
public:
    bool Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, const HardwareInfo& hw, StudioCallbacks cb);
    void Shutdown();

    void Open();
    void Close();
    bool IsOpen() const { return open_; }

    void UpdateAndRender(float totalTime, AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw,
                         double avgGpuMs, float cpuPct, float ramPct, bool zeroFlashActive, bool occluded,
                         const std::wstring& lastExternalProc = L"", float selfCpuPct = 0.0f);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void HandleClick(int dipX, int dipY, AppConfig& cfg);
    void HandleSliderDrag(int dipX, int dipY, AppConfig& cfg);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;
    HardwareInfo hw_{};
    StudioCallbacks cb_{};

    HWND hwnd_ = nullptr;
    CompSurface surf_{};
    bool open_ = false;
    int activeTab_ = 0;
    int draggingSlider_ = -1;
    bool needsRedraw_ = true;

    AppConfig* boundCfg_ = nullptr;
    bool zeroFlashActive_ = false;
    double lastGpuMs_ = 0.0;
    float lastCpu_ = 0.0f;
    float lastRam_ = 0.0f;
    float lastSelfCpu_ = 0.0f;
    bool lastOccluded_ = false;
    float perfRedrawTimer_ = 0.0f;
    std::wstring lastExternalProc_;

    int winW_ = 740;
    int winH_ = 520;
    static StudioWindow* s_inst_;
};

} // namespace lequ
