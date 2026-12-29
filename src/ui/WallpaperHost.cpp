#include "WallpaperHost.hpp"
#include "vs_fullscreen.h"
#include "ps_liquid_wallpaper.h"
#include "ps_blit.h"
#include <d3dcompiler.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>

namespace lequ {

namespace {
struct alignas(16) WallpaperCBData {
    float resAndTime[4];
    float mouseAndAudio[4];
    float colorA[4];
    float colorB[4];
    float colorC[4];
    float bgBase[4];
    float params[4];
    float ripples[8][4];
};
} // namespace

LRESULT CALLBACK WallpaperHost::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND WallpaperHost::FindWallpaperParent() const {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return nullptr;

    ULONG_PTR res = 0;
    SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL, 1000, &res);

    // Classic Win10 / Win11 <= 23H2 search: WorkerW sibling behind SHELLDLL_DefView's parent
    struct Search {
        HWND workerW = nullptr;
        static BOOL CALLBACK EnumProc(HWND h, LPARAM lp) {
            auto* s = reinterpret_cast<Search*>(lp);
            HWND def = FindWindowExW(h, nullptr, L"SHELLDLL_DefView", nullptr);
            if (def) {
                s->workerW = FindWindowExW(nullptr, h, L"WorkerW", nullptr);
                return FALSE;
            }
            return TRUE;
        }
    } search;
    EnumWindows(Search::EnumProc, reinterpret_cast<LPARAM>(&search));
    if (search.workerW) {
        ShowWindow(search.workerW, SW_SHOWNOACTIVATE);
        return search.workerW;
    }

    // Windows 11 24H2 raised-desktop hierarchy: WorkerW lives inside Progman; ensure it sits behind SHELLDLL_DefView
    HWND defView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    HWND childWorker = FindWindowExW(progman, nullptr, L"WorkerW", nullptr);
    if (childWorker) {
        ShowWindow(childWorker, SW_SHOWNOACTIVATE);
        if (defView) SetWindowPos(childWorker, defView, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return childWorker;
    }

    return progman;
}

bool WallpaperHost::Init(HINSTANCE hInst, D3DContext* ctx, const AppConfig& cfg, const HardwareInfo& hw) {
    hInst_ = hInst;
    ctx_ = ctx;
    if (!ctx_ || !ctx_->Device()) return false;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst;
    wc.lpfnWndProc = WndProc;
    wc.lpszClassName = L"LequWallpaperClass";
    RegisterClassExW(&wc);

    auto* dev = ctx_->Device();
    if (FAILED(dev->CreateVertexShader(g_vsFullscreen, sizeof(g_vsFullscreen), nullptr, &vs_))) return false;
    if (FAILED(dev->CreatePixelShader(g_psLiquidWallpaper, sizeof(g_psLiquidWallpaper), nullptr, &psWallpaper_))) return false;
    if (FAILED(dev->CreatePixelShader(g_psBlit, sizeof(g_psBlit), nullptr, &psBlit_))) return false;

    kawase_.Init(dev);

    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof(WallpaperCBData);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&bd, nullptr, &cb_))) return false;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    dev->CreateSamplerState(&sd, &linearClamp_);

    return CreateWallpaperTargets(cfg, hw);
}

void WallpaperHost::Shutdown() {
    DestroyWallpaperTargets();
    kawase_.Shutdown();
    linearClamp_.Reset();
    cb_.Reset();
    psBlit_.Reset();
    psWallpaper_.Reset();
    vs_.Reset();
    ctx_ = nullptr;
}

void WallpaperHost::ReattachToDesktop() {
    HWND parent = FindWallpaperParent();
    for (auto& mt : targets_) {
        if (!mt.hwnd) continue;
        if (parent) {
            SetParent(mt.hwnd, parent);
            POINT origin{ mt.rect.left, mt.rect.top };
            ScreenToClient(parent, &origin);
            SetWindowPos(mt.hwnd, HWND_TOP, origin.x, origin.y, mt.winW, mt.winH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }
}

void WallpaperHost::DestroyWallpaperTargets() {
    if (ctx_ && ctx_->Context()) ctx_->Context()->OMSetRenderTargets(0, nullptr, nullptr);
    for (auto& mt : targets_) {
        mt.backbufferRtv.Reset();
        mt.offscreenSrv.Reset();
        mt.offscreenRtv.Reset();
        mt.offscreenTex.Reset();
        mt.swapChain.Reset();
        if (mt.hwnd) {
            DestroyWindow(mt.hwnd);
            mt.hwnd = nullptr;
        }
    }
    targets_.clear();
}

bool WallpaperHost::CreateWallpaperTargets(const AppConfig& cfg, const HardwareInfo& hw) {
    DestroyWallpaperTargets();
    activeScaleTier_ = EffectiveTier(cfg, hw);
    const float scale = TierResolutionScale(activeScaleTier_);
    HWND parent = FindWallpaperParent();

    struct MonList {
        std::vector<std::pair<HMONITOR, RECT>> list;
    } ml;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR hMon, HDC, LPRECT prc, LPARAM lp) -> BOOL {
        auto* p = reinterpret_cast<MonList*>(lp);
        p->list.emplace_back(hMon, *prc);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ml));

    if (ml.list.empty()) {
        RECT r{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        ml.list.emplace_back(nullptr, r);
    }

    for (const auto& entry : ml.list) {
        MonitorTarget mt{};
        mt.monitor = entry.first;
        mt.rect = entry.second;
        mt.winW = std::max(64, static_cast<int>(mt.rect.right - mt.rect.left));
        mt.winH = std::max(64, static_cast<int>(mt.rect.bottom - mt.rect.top));
        mt.shaderW = std::max(160, static_cast<int>(mt.winW * scale));
        mt.shaderH = std::max(90, static_cast<int>(mt.winH * scale));

        DWORD style = parent ? WS_CHILD | WS_VISIBLE : WS_POPUP | WS_VISIBLE;
        DWORD exStyle = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;

        POINT pos{ mt.rect.left, mt.rect.top };
        if (parent) ScreenToClient(parent, &pos);

        mt.hwnd = CreateWindowExW(exStyle, L"LequWallpaperClass", L"LequWallpaper",
                                  style, pos.x, pos.y, mt.winW, mt.winH, parent, nullptr, hInst_, nullptr);
        if (!mt.hwnd) continue;

        if (!parent) {
            SetWindowPos(mt.hwnd, HWND_BOTTOM, mt.rect.left, mt.rect.top, mt.winW, mt.winH, SWP_NOACTIVATE);
        } else {
            // Ensure wallpaper sits behind SHELLDLL_DefView if inside Progman
            HWND defView = FindWindowExW(parent, nullptr, L"SHELLDLL_DefView", nullptr);
            if (defView) SetWindowPos(mt.hwnd, defView, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }

        // Offscreen adaptive resolution render target (0.35x .. 1.0x for low-end GPU speed)
        D3D11_TEXTURE2D_DESC td{};
        td.Width = static_cast<UINT>(mt.shaderW);
        td.Height = static_cast<UINT>(mt.shaderH);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (SUCCEEDED(ctx_->Device()->CreateTexture2D(&td, nullptr, &mt.offscreenTex))) {
            ctx_->Device()->CreateRenderTargetView(mt.offscreenTex.Get(), nullptr, &mt.offscreenRtv);
            ctx_->Device()->CreateShaderResourceView(mt.offscreenTex.Get(), nullptr, &mt.offscreenSrv);
        }

        // Native-size swapchain (100% compatible with FLIP_DISCARD and DISCARD fallback on all Intel/AMD/NVIDIA GPUs)
        DXGI_SWAP_CHAIN_DESC1 scDesc{};
        scDesc.Width = static_cast<UINT>(mt.winW);
        scDesc.Height = static_cast<UINT>(mt.winH);
        scDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        scDesc.SampleDesc.Count = 1;
        scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scDesc.BufferCount = 2;
        scDesc.Scaling = DXGI_SCALING_NONE;
        scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

        if (FAILED(ctx_->DxgiFactory()->CreateSwapChainForHwnd(ctx_->Device(), mt.hwnd, &scDesc, nullptr, nullptr, &mt.swapChain))) {
            scDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
            scDesc.BufferCount = 1;
            scDesc.Scaling = DXGI_SCALING_STRETCH;
            ctx_->DxgiFactory()->CreateSwapChainForHwnd(ctx_->Device(), mt.hwnd, &scDesc, nullptr, nullptr, &mt.swapChain);
        }

        if (mt.swapChain) {
            ComPtr<ID3D11Texture2D> bb;
            if (SUCCEEDED(mt.swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), &bb))) {
                ctx_->Device()->CreateRenderTargetView(bb.Get(), nullptr, &mt.backbufferRtv);
            }
        }
        targets_.push_back(std::move(mt));
    }

    return !targets_.empty();
}

bool WallpaperHost::IsDesktopOccluded(const MonitorTarget& mt) const {
    QUERY_USER_NOTIFICATION_STATE state{};
    if (SUCCEEDED(SHQueryUserNotificationState(&state))) {
        if (state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_PRESENTATION_MODE) {
            return true;
        }
    }

    HWND fg = GetForegroundWindow();
    if (!fg || !IsWindowVisible(fg) || IsIconic(fg)) return false;

    wchar_t cls[64]{};
    GetClassNameW(fg, cls, 64);
    if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
        wcsncmp(cls, L"Lequ", 4) == 0) {
        return false;
    }

    RECT rc{};
    if (!GetWindowRect(fg, &rc)) return false;
    RECT inter{};
    if (!IntersectRect(&inter, &rc, &mt.rect)) return false;

    double monArea = static_cast<double>(mt.winW) * mt.winH;
    double covArea = static_cast<double>(inter.right - inter.left) * (inter.bottom - inter.top);
    return (monArea > 0.0) && (covArea / monArea >= 0.94);
}

void WallpaperHost::UpdateRipples(float dt, const AppConfig& cfg) {
    for (auto& r : ripples_) {
        if (r.age >= 0.0f) {
            r.age += dt;
            if (r.age > 1.85f) r.age = -1.0f;
        }
    }

    const bool leftDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    if (cfg.clickRipples && leftDown && !wasLeftDown_) {
        HWND fg = GetForegroundWindow();
        wchar_t cls[64]{};
        if (fg) GetClassNameW(fg, cls, 64);
        const bool onDesktop = (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0);
        if (onDesktop) {
            POINT pt{};
            GetCursorPos(&pt);
            for (const auto& mt : targets_) {
                if (PtInRect(&mt.rect, pt)) {
                    ripples_[nextRipple_] = {
                        static_cast<float>(pt.x - mt.rect.left) / std::max(1, mt.winW),
                        static_cast<float>(pt.y - mt.rect.top) / std::max(1, mt.winH),
                        0.0f,
                        1.0f
                    };
                    nextRipple_ = (nextRipple_ + 1) % 8;
                    break;
                }
            }
        }
    }
    wasLeftDown_ = leftDown;
}

void WallpaperHost::RenderTick(float dt, float totalTime, const AppConfig& cfg, const ThemePreset& theme,
                               const HardwareInfo& hw, const AudioBands& audio) {
    if (!ctx_ || !ctx_->Context()) return;

    RenderTier tier = EffectiveTier(cfg, hw);
    if (tier != activeScaleTier_) {
        CreateWallpaperTargets(cfg, hw);
    }

    POINT curMouse{};
    GetCursorPos(&curMouse);
    if (curMouse.x != lastMouse_.x || curMouse.y != lastMouse_.y) {
        idleTimer_ = 0.0f;
        lastMouse_ = curMouse;
    } else {
        idleTimer_ += dt;
    }

    UpdateRipples(dt, cfg);

    // Adaptive FPS pacing: drop gracefully to idle FPS when user isn't interacting
    const bool isIdle = (idleTimer_ > 5.0f && audio.bass < 0.05f);
    const int targetFps = isIdle ? TierIdleFps(tier) : TierTargetFps(tier);
    const float minFrameDt = 1.0f / static_cast<float>(std::max(5, targetFps));
    accumRenderDt_ += dt;
    if (accumRenderDt_ < minFrameDt) return;
    accumRenderDt_ = 0.0f;

    auto* devCtx = ctx_->Context();
    bool anyRendered = false;
    bool allOccluded = true;

    LARGE_INTEGER freq{}, t0{}, t1{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    for (auto& mt : targets_) {
        if (!mt.swapChain || !mt.backbufferRtv) continue;
        if (cfg.autoPauseFullscreen && IsDesktopOccluded(mt)) {
            continue;
        }
        allOccluded = false;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(devCtx->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            auto* d = reinterpret_cast<WallpaperCBData*>(mapped.pData);
            d->resAndTime[0] = static_cast<float>(mt.shaderW);
            d->resAndTime[1] = static_cast<float>(mt.shaderH);
            d->resAndTime[2] = totalTime;
            d->resAndTime[3] = cfg.gamingFocusMode ? 0.0f : theme.waveSpeed;

            const float mx = std::clamp(static_cast<float>(curMouse.x - mt.rect.left) / std::max(1, mt.winW), 0.0f, 1.0f);
            const float my = std::clamp(static_cast<float>(curMouse.y - mt.rect.top) / std::max(1, mt.winH), 0.0f, 1.0f);
            d->mouseAndAudio[0] = mx;
            d->mouseAndAudio[1] = my;
            d->mouseAndAudio[2] = cfg.musicReactive ? audio.bass : 0.0f;
            d->mouseAndAudio[3] = cfg.musicReactive ? (audio.mid + audio.high) * 0.5f : 0.0f;

            d->colorA[0] = theme.colorA.r; d->colorA[1] = theme.colorA.g; d->colorA[2] = theme.colorA.b; d->colorA[3] = 1.0f;
            d->colorB[0] = theme.colorB.r; d->colorB[1] = theme.colorB.g; d->colorB[2] = theme.colorB.b; d->colorB[3] = 1.0f;
            d->colorC[0] = theme.colorC.r; d->colorC[1] = theme.colorC.g; d->colorC[2] = theme.colorC.b; d->colorC[3] = 1.0f;
            d->bgBase[0] = theme.bgBase.r; d->bgBase[1] = theme.bgBase.g; d->bgBase[2] = theme.bgBase.b; d->bgBase[3] = 1.0f;

            d->params[0] = static_cast<float>(static_cast<int>(tier));
            d->params[1] = theme.chromaticEdge;
            d->params[2] = theme.refraction;
            d->params[3] = theme.blurStrength;

            for (int i = 0; i < 8; ++i) {
                d->ripples[i][0] = ripples_[i].x;
                d->ripples[i][1] = ripples_[i].y;
                d->ripples[i][2] = ripples_[i].age;
                d->ripples[i][3] = ripples_[i].strength;
            }
            devCtx->Unmap(cb_.Get(), 0);
        }

        // 1. Render fluid shader to adaptive offscreen target
        D3D11_VIEWPORT vpShader{ 0, 0, static_cast<float>(mt.shaderW), static_cast<float>(mt.shaderH), 0.0f, 1.0f };
        devCtx->RSSetViewports(1, &vpShader);
        devCtx->IASetInputLayout(nullptr);
        devCtx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        devCtx->VSSetShader(vs_.Get(), nullptr, 0);
        devCtx->PSSetShader(psWallpaper_.Get(), nullptr, 0);
        devCtx->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());

        if (mt.offscreenRtv && mt.offscreenSrv && psBlit_) {
            ID3D11ShaderResourceView* nullSrv = nullptr;
            devCtx->PSSetShaderResources(0, 1, &nullSrv);
            devCtx->OMSetRenderTargets(1, mt.offscreenRtv.GetAddressOf(), nullptr);
            devCtx->Draw(3, 0);
            devCtx->OMSetRenderTargets(0, nullptr, nullptr);

            // Optional dual-pass Kawase softening when blurStrength > 0.55 on Lite+
            ID3D11ShaderResourceView* finalSrv = mt.offscreenSrv.Get();
            if (theme.blurStrength > 0.55f && tier >= RenderTier::Lite) {
                finalSrv = kawase_.Blur(devCtx, finalSrv, mt.shaderW, mt.shaderH, std::min(2, TierKawasePasses(tier)));
            }

            // 2. Upscale blit onto native swapchain backbuffer
            D3D11_VIEWPORT vpOut{ 0, 0, static_cast<float>(mt.winW), static_cast<float>(mt.winH), 0.0f, 1.0f };
            devCtx->RSSetViewports(1, &vpOut);
            devCtx->OMSetRenderTargets(1, mt.backbufferRtv.GetAddressOf(), nullptr);
            devCtx->PSSetShader(psBlit_.Get(), nullptr, 0);
            devCtx->PSSetSamplers(0, 1, linearClamp_.GetAddressOf());
            devCtx->PSSetShaderResources(0, 1, &finalSrv);
            devCtx->Draw(3, 0);
            devCtx->PSSetShaderResources(0, 1, &nullSrv);
            devCtx->OMSetRenderTargets(0, nullptr, nullptr);
        } else {
            D3D11_VIEWPORT vpOut{ 0, 0, static_cast<float>(mt.winW), static_cast<float>(mt.winH), 0.0f, 1.0f };
            devCtx->RSSetViewports(1, &vpOut);
            devCtx->OMSetRenderTargets(1, mt.backbufferRtv.GetAddressOf(), nullptr);
            devCtx->Draw(3, 0);
            devCtx->OMSetRenderTargets(0, nullptr, nullptr);
        }

        HRESULT phr = mt.swapChain->Present(0, 0);
        if (phr == DXGI_ERROR_DEVICE_REMOVED || phr == DXGI_ERROR_DEVICE_RESET) {
            CreateWallpaperTargets(cfg, hw);
            break;
        }
        anyRendered = true;
    }

    pausedByOcclusion_ = allOccluded;
    if (anyRendered) {
        QueryPerformanceCounter(&t1);
        double ms = (static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0) / std::max<LONGLONG>(1, freq.QuadPart);
        avgFrameMs_ = avgFrameMs_ * 0.90 + ms * 0.10;
    }
}

} // namespace lequ
