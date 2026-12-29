#pragma once
#include "../core/Types.hpp"
#include "../core/HardwareProfiler.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/GlassRenderer.hpp"
#include <dwmapi.h>
#include <functional>
#include <string>
#include <vector>

namespace lequ {

struct DockCallbacks {
    std::function<void()> onLaunchpad;
    std::function<void()> onSpotlight;
    std::function<void()> onOpenStudio;
    std::function<void(const std::wstring& path, const std::wstring& args)> onLaunchItem;
};

class DockWindow {
public:
    bool Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, const HardwareInfo& hw, DockCallbacks cb);
    void Shutdown();

    void SyncPins(const AppConfig& cfg);
    void UpdateAndRender(float dt, float totalTime, const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw);

    void SetVisible(bool visible);
    bool IsVisible() const { return visible_; }
    bool IsAnimating() const { return animatingNow_; }

private:
    struct DockItem {
        std::wstring title;
        std::wstring target;
        std::wstring args;
        bool isSeparator = false;
        bool isBuiltinAction = false; // launchpad, spotlight, studio, trash
        bool isFolderStack = false;
        bool isRunning = false;
        HWND runningHwnd = nullptr;
        D2D1_RECT_F hitRc{};
        SpringFloat scaleSpring{ 1.0f, 1.0f, 0.0f, 280.0f, 24.0f };
        SpringFloat bounceSpring{ 0.0f, 0.0f, 0.0f, 240.0f, 18.0f };
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK PreviewWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK StackWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void HandleClick(int dipX, int dipY);
    void UpdateRunningState();
    void UpdateDwmPreview(int hoveredIndex, float itemCenterDipX, const ThemePreset& theme);
    void HideDwmPreview();
    void ShowFolderStackPopup(const DockItem& item, float itemCenterDipX);
    void HideFolderStackPopup();
    void RenderFolderStack(const ThemePreset& theme);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;
    HardwareInfo hw_{};
    DockCallbacks cb_{};

    HWND hwnd_ = nullptr;
    CompSurface surf_{};

    HWND previewHwnd_ = nullptr;
    CompSurface previewSurf_{};
    HTHUMBNAIL dwmThumb_ = nullptr;
    HWND thumbSourceHwnd_ = nullptr;
    std::wstring previewTitle_;

    HWND stackHwnd_ = nullptr;
    CompSurface stackSurf_{};
    bool stackOpen_ = false;
    std::wstring stackFolder_;
    struct StackEntry {
        std::wstring name;
        std::wstring fullPath;
    };
    std::vector<StackEntry> stackEntries_;
    ThemePreset lastTheme_{};

    std::vector<DockItem> items_;
    int hoveredIndex_ = -1;
    bool mouseInside_ = false;
    bool visible_ = true;
    bool animatingNow_ = false;
    bool lastDark_ = false;
    bool needsRedraw_ = true;

    SpringFloat hideOffsetSpring_{ 0.0f, 0.0f, 0.0f, 200.0f, 22.0f };
    float runningCheckTimer_ = 0.0f;
    int winW_ = 760;
    int winH_ = 112;
    int winX_ = 0;
    int winY_ = 0;

    static DockWindow* s_inst_;
};

} // namespace lequ
