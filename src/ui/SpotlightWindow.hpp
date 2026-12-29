#pragma once
#include "../core/Types.hpp"
#include "../core/HardwareProfiler.hpp"
#include "../core/SpotlightIndex.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/GlassRenderer.hpp"
#include <functional>
#include <string>
#include <vector>

namespace lequ {

class SpotlightWindow {
public:
    bool Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, SpotlightIndex* index,
                const HardwareInfo& hw, std::function<void(const SpotlightEntry&)> onExecute);
    void Shutdown();

    void OpenSpotlight();
    void OpenClipboardHistory();
    void Close();
    bool IsOpen() const { return open_; }

    void Render(float timeSec, const ThemePreset& theme, const HardwareInfo& hw);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void RefreshResults();
    void ExecuteSelected();

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;
    SpotlightIndex* index_ = nullptr;
    HardwareInfo hw_{};
    std::function<void(const SpotlightEntry&)> onExecute_;

    HWND hwnd_ = nullptr;
    CompSurface surf_{};
    bool open_ = false;
    ULONGLONG lastClosedTick_ = 0;
    bool clipboardMode_ = false;
    std::wstring query_;
    std::vector<SpotlightEntry> results_;
    int selectedIdx_ = 0;
    bool needsRedraw_ = true;

    int winW_ = 640;
    int winH_ = 440;
    static SpotlightWindow* s_inst_;
};

} // namespace lequ
