#pragma once
#include "../core/Types.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/GlassRenderer.hpp"
#include <string>

namespace lequ {

class SplashWindow {
public:
    bool Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, bool isShellBootCurtain);
    void Destroy();

    void SetStatusText(const std::wstring& status, float progress01);
    void RenderFrame(float timeSec, const ThemePreset& theme, float opacity = 1.0f);
    void ShowImmediate();
    void FadeOutAndClose(int durationMs, const ThemePreset& theme);
    bool IsOpen() const { return hwnd_ != nullptr; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    GlassRenderer* glass_ = nullptr;
    HWND hwnd_ = nullptr;
    CompSurface surf_{};
    std::wstring status_ = L"Preparing Liquid Glass Environment…";
    float progress_ = 0.15f;
    bool shellCurtain_ = false;
};

} // namespace lequ
