#pragma once
#include "../core/Types.hpp"
#include "../core/HardwareProfiler.hpp"
#include "../core/AudioEngine.hpp"
#include "../gfx/D3DContext.hpp"
#include "../gfx/KawaseBlurPass.hpp"
#include <array>
#include <vector>

namespace lequ {

class WallpaperHost {
public:
    bool Init(HINSTANCE hInst, D3DContext* ctx, const AppConfig& cfg, const HardwareInfo& hw);
    void Shutdown();
    void ReattachToDesktop();

    void RenderTick(float dt, float totalTime, const AppConfig& cfg, const ThemePreset& theme,
                    const HardwareInfo& hw, const AudioBands& audio);

    double AverageGpuFrameMs() const { return avgFrameMs_; }
    bool IsOccludedPaused() const { return pausedByOcclusion_; }

private:
    struct Ripple {
        float x = 0.0f;
        float y = 0.0f;
        float age = -1.0f;
        float strength = 1.0f;
    };

    struct MonitorTarget {
        HMONITOR monitor = nullptr;
        RECT rect{};
        HWND hwnd = nullptr;
        ComPtr<IDXGISwapChain1> swapChain;
        ComPtr<ID3D11Texture2D> offscreenTex;
        ComPtr<ID3D11RenderTargetView> offscreenRtv;
        ComPtr<ID3D11ShaderResourceView> offscreenSrv;
        ComPtr<ID3D11RenderTargetView> backbufferRtv;
        int shaderW = 0;
        int shaderH = 0;
        int winW = 0;
        int winH = 0;
    };

    bool CreateWallpaperTargets(const AppConfig& cfg, const HardwareInfo& hw);
    void DestroyWallpaperTargets();
    HWND FindWallpaperParent() const;
    bool IsDesktopOccluded(const MonitorTarget& mt) const;
    void UpdateRipples(float dt, const AppConfig& cfg);

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    HINSTANCE hInst_ = nullptr;
    D3DContext* ctx_ = nullptr;
    KawaseBlurPass kawase_{};
    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> psWallpaper_;
    ComPtr<ID3D11PixelShader> psBlit_;
    ComPtr<ID3D11Buffer> cb_;
    ComPtr<ID3D11SamplerState> linearClamp_;

    std::vector<MonitorTarget> targets_;
    std::array<Ripple, 8> ripples_{};
    int nextRipple_ = 0;
    bool wasLeftDown_ = false;
    POINT lastMouse_{};
    float idleTimer_ = 0.0f;
    float accumRenderDt_ = 0.0f;
    double avgFrameMs_ = 2.0;
    bool pausedByOcclusion_ = false;
    RenderTier activeScaleTier_ = RenderTier::Balanced;
};

} // namespace lequ
