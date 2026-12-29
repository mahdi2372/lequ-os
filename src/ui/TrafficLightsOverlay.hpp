#pragma once
#include "../core/Types.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/GlassRenderer.hpp"

namespace lequ {

// Floating macOS Traffic-Light (Minimize / Zoom / Close) caption replacer
// Anchored neatly over the active Windows app's top-right caption buttons so tabs are never blocked
class TrafficLightsOverlay {
public:
    bool Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass);
    void Shutdown();

    void UpdateAndRender(const AppConfig& cfg, const ThemePreset& theme);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void HandleClick(int dipX);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;

    HWND hwnd_ = nullptr;
    CompSurface surf_{};
    HWND trackedTarget_ = nullptr;
    HWND lastCheckedFg_ = nullptr;
    bool lastCheckedEligible_ = false;
    ULONGLONG lastRecheckTick_ = 0;
    RECT lastTargetRect_{};
    int hoveredDot_ = -1; // 0=Min(yellow), 1=Zoom(green), 2=Close(red)
    bool needsRedraw_ = true;
    bool lastDark_ = false;
    int winW_ = 132;
    int winH_ = 28;

    static TrafficLightsOverlay* s_inst_;
};

} // namespace lequ
