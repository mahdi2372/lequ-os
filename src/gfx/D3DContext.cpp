#include "D3DContext.hpp"
#include <dwmapi.h>
#include <algorithm>

namespace lequ {

namespace {
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

struct ACCENT_POLICY {
    int AccentState;
    int AccentFlags;
    DWORD GradientColor;
    int AnimationId;
};
struct WINDOWCOMPOSITIONATTRIBDATA {
    int Attrib;
    PVOID pvData;
    SIZE_T cbData;
};
using SetWcaFn = BOOL(WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);
} // namespace

bool D3DContext::Init() {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL chosen{};

    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                   levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                                   &d3dDevice_, &chosen, &d3dContext_);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                               levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                               &d3dDevice_, &chosen, &d3dContext_);
    }
    if (FAILED(hr) || !d3dDevice_) return false;

    ComPtr<IDXGIDevice> dxgiDev;
    if (FAILED(d3dDevice_.As(&dxgiDev))) return false;

    ComPtr<IDXGIAdapter> adapter;
    if (SUCCEEDED(dxgiDev->GetAdapter(&adapter))) {
        adapter->GetParent(__uuidof(IDXGIFactory2), &dxgiFactory_);
    }
    if (!dxgiFactory_) return false;

    D2D1_FACTORY_OPTIONS d2dOpts{};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory2), &d2dOpts, &d2dFactory_))) {
        return false;
    }
    if (FAILED(d2dFactory_->CreateDevice(dxgiDev.Get(), &d2dDevice_))) return false;
    if (FAILED(d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d2dContext_))) return false;

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2),
                                   reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) {
        return false;
    }

    if (FAILED(DCompositionCreateDevice(dxgiDev.Get(), __uuidof(IDCompositionDevice), &dcompDevice_))) {
        return false;
    }

    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_IWICImagingFactory, reinterpret_cast<void**>(wicFactory_.GetAddressOf()));
    return true;
}

void D3DContext::Shutdown() {
    if (d2dContext_) d2dContext_->SetTarget(nullptr);
    wicFactory_.Reset();
    dcompDevice_.Reset();
    dwriteFactory_.Reset();
    d2dContext_.Reset();
    d2dDevice_.Reset();
    d2dFactory_.Reset();
    dxgiFactory_.Reset();
    d3dContext_.Reset();
    d3dDevice_.Reset();
}

bool D3DContext::CreateCompSurface(HWND hwnd, int width, int height, CompSurface& out) {
    DestroyCompSurface(out);
    if (!hwnd || !dxgiFactory_ || !dcompDevice_) return false;

    width = std::max(1, width);
    height = std::max(1, height);
    out.hwnd = hwnd;
    out.dpiScale = GetDpiScaleForWindow(hwnd);

    DXGI_SWAP_CHAIN_DESC1 scDesc{};
    scDesc.Width = static_cast<UINT>(width);
    scDesc.Height = static_cast<UINT>(height);
    scDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scDesc.SampleDesc.Count = 1;
    scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scDesc.BufferCount = 2;
    scDesc.Scaling = DXGI_SCALING_STRETCH;
    scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    scDesc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    if (FAILED(dxgiFactory_->CreateSwapChainForComposition(d3dDevice_.Get(), &scDesc, nullptr, &out.swapChain))) {
        return false;
    }
    if (FAILED(dcompDevice_->CreateTargetForHwnd(hwnd, TRUE, &out.compTarget))) return false;
    if (FAILED(dcompDevice_->CreateVisual(&out.compVisual))) return false;
    if (FAILED(out.compVisual->SetContent(out.swapChain.Get()))) return false;
    if (FAILED(out.compTarget->SetRoot(out.compVisual.Get()))) return false;
    dcompDevice_->Commit();

    return ResizeCompSurface(out, width, height, out.dpiScale);
}

bool D3DContext::ResizeCompSurface(CompSurface& surf, int width, int height, float dpiScale) {
    if (!surf.swapChain || !d2dContext_) return false;
    width = std::max(1, width);
    height = std::max(1, height);
    surf.dpiScale = dpiScale;

    if (surf.width != width || surf.height != height || !surf.targetBitmap) {
        d2dContext_->SetTarget(nullptr);
        surf.targetBitmap.Reset();
        if (surf.width != width || surf.height != height) {
            if (FAILED(surf.swapChain->ResizeBuffers(2, static_cast<UINT>(width), static_cast<UINT>(height),
                                                     DXGI_FORMAT_B8G8R8A8_UNORM, 0))) {
                return false;
            }
        }
        surf.width = width;
        surf.height = height;

        ComPtr<IDXGISurface> dxgiSurf;
        if (FAILED(surf.swapChain->GetBuffer(0, __uuidof(IDXGISurface), &dxgiSurf))) return false;

        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f * dpiScale, 96.0f * dpiScale);
        if (FAILED(d2dContext_->CreateBitmapFromDxgiSurface(dxgiSurf.Get(), &bp, &surf.targetBitmap))) {
            return false;
        }
    }
    return true;
}

void D3DContext::DestroyCompSurface(CompSurface& surf) {
    if (d2dContext_) d2dContext_->SetTarget(nullptr);
    surf.targetBitmap.Reset();
    surf.compVisual.Reset();
    surf.compTarget.Reset();
    surf.swapChain.Reset();
    surf.hwnd = nullptr;
    surf.width = 0;
    surf.height = 0;
}

bool D3DContext::BeginDraw(CompSurface& surf) {
    if (!d2dContext_ || !surf.targetBitmap) return false;
    d2dContext_->SetTarget(surf.targetBitmap.Get());
    d2dContext_->SetDpi(96.0f * surf.dpiScale, 96.0f * surf.dpiScale);
    d2dContext_->SetTransform(D2D1::Matrix3x2F::Identity());
    d2dContext_->BeginDraw();
    d2dContext_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    return true;
}

bool D3DContext::EndDraw(CompSurface& surf, bool commitDcomp) {
    if (!d2dContext_ || !surf.swapChain) return false;
    HRESULT hr = d2dContext_->EndDraw();
    d2dContext_->SetTarget(nullptr);
    if (FAILED(hr)) return false;
    surf.swapChain->Present(0, 0);
    if (commitDcomp && dcompDevice_) dcompDevice_->Commit();
    return true;
}

float D3DContext::GetPrimaryMonitorDpiScale() {
    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    if (HMODULE shcore = LoadLibraryW(L"shcore.dll")) {
        using GetDpiForMonFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        auto fn = reinterpret_cast<GetDpiForMonFn>(GetProcAddress(shcore, "GetDpiForMonitor"));
        if (fn) {
            UINT dx = 96, dy = 96;
            if (SUCCEEDED(fn(prim, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy)) && dx >= 96) {
                FreeLibrary(shcore);
                return static_cast<float>(dx) / 96.0f;
            }
        }
        FreeLibrary(shcore);
    }
    HDC hdc = GetDC(nullptr);
    int logpx = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);
    return (logpx >= 96) ? (static_cast<float>(logpx) / 96.0f) : 1.0f;
}

float D3DContext::GetDpiScaleForWindow(HWND hwnd) {
    if (!hwnd) return GetPrimaryMonitorDpiScale();
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        using GetDpiFn = UINT(WINAPI*)(HWND);
        auto fn = reinterpret_cast<GetDpiFn>(GetProcAddress(u32, "GetDpiForWindow"));
        if (fn) {
            UINT dpi = fn(hwnd);
            if (dpi >= 96) return static_cast<float>(dpi) / 96.0f;
        }
    }
    return GetPrimaryMonitorDpiScale();
}

void D3DContext::ApplyNativeGlassBackdrop(HWND hwnd, int cornerRadiusPx, bool darkMode, bool useAcrylic, bool isWin11) {
    if (!hwnd) return;
    MARGINS m{ -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(hwnd, &m);

    BOOL dk = darkMode ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dk, sizeof(dk));

    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (cornerRadiusPx > 12 && rc.right > 0 && rc.bottom > 0) {
        HRGN rgn = CreateRoundRectRgn(0, 0, rc.right + 1, rc.bottom + 1, cornerRadiusPx * 2, cornerRadiusPx * 2);
        if (rgn) SetWindowRgn(hwnd, rgn, TRUE);
    } else if (cornerRadiusPx == 0) {
        SetWindowRgn(hwnd, nullptr, TRUE);
    }

    if (isWin11) {
        DWORD corner = (cornerRadiusPx > 0) ? 2u : 1u; // DWMWCP_ROUND / DONOTROUND
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        DWORD backdrop = useAcrylic ? 3u : 0u; // DWMSBT_TRANSIENTWINDOW
        DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    } else if (useAcrylic) {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) {
            auto fn = reinterpret_cast<SetWcaFn>(GetProcAddress(u32, "SetWindowCompositionAttribute"));
            if (fn) {
                ACCENT_POLICY pol{ 4, 2, darkMode ? 0x50101624u : 0x35EAF4FFu, 0 };
                WINDOWCOMPOSITIONATTRIBDATA data{ 19, &pol, sizeof(pol) };
                fn(hwnd, &data);
            }
        }
    }
}

} // namespace lequ
