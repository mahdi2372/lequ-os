#pragma once
#include "../core/Types.hpp"
#include "../core/HardwareProfiler.hpp"
#include "../core/AudioEngine.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/GlassRenderer.hpp"
#include <functional>
#include <string>

namespace lequ {

struct TelemetryStats {
    float cpuPct = 0.0f;
    float ramPct = 0.0f;
    float usedRamGB = 0.0f;
    float totalRamGB = 8.0f;
    float netDownKBps = 0.0f;
    float netUpKBps = 0.0f;
};

class WidgetsOverlay {
public:
    bool Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, AudioEngine* audio,
                const HardwareInfo& hw, std::function<void(const WidgetLayout&)> onLayoutChanged);
    void Shutdown();

    void SetVisible(bool visible);
    void UpdateAndRender(float dt, float totalTime, AppConfig& cfg, const ThemePreset& theme,
                         const TelemetryStats& stats, const NowPlayingInfo& media);

private:
    enum WidgetKind { W_None = -1, W_Clock = 0, W_Telemetry = 1, W_Media = 2, W_Note = 3, W_Weather = 4 };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void HandleMouseDown(int dipX, int dipY);
    void HandleMouseMove(int dipX, int dipY);
    void HandleMouseUp();
    void FetchWeatherAsyncIfNeeded(const std::wstring& city);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;
    AudioEngine* audio_ = nullptr;
    HardwareInfo hw_{};
    std::function<void(const WidgetLayout&)> onLayoutChanged_;

    HWND hwnd_ = nullptr;
    CompSurface surf_{};
    bool visible_ = true;
    bool needsRedraw_ = true;
    HWND lastBottomFg_ = nullptr;
    int lastSec_ = -1;

    WidgetKind dragging_ = W_None;
    float dragOffX_ = 0.0f, dragOffY_ = 0.0f;
    WidgetLayout* activeLayout_ = nullptr;
    AppConfig cachedCfg_{};

    std::wstring weatherText_ = L"26°C  Clear Sky";
    bool weatherFetched_ = false;
    int winW_ = 300;
    int winH_ = 700;
    static WidgetsOverlay* s_inst_;
};

} // namespace lequ
