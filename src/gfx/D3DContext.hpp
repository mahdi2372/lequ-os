#pragma once
#include "../core/Types.hpp"
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1_2.h>
#include <dwrite_2.h>
#include <dcomp.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace lequ {

using Microsoft::WRL::ComPtr;

struct CompSurface {
    HWND hwnd = nullptr;
    int width = 0;
    int height = 0;
    float dpiScale = 1.0f;
    ComPtr<IDXGISwapChain1> swapChain;
    ComPtr<IDCompositionTarget> compTarget;
    ComPtr<IDCompositionVisual> compVisual;
    ComPtr<ID2D1Bitmap1> targetBitmap;
};

class D3DContext {
public:
    bool Init();
    void Shutdown();

    ID3D11Device* Device() const { return d3dDevice_.Get(); }
    ID3D11DeviceContext* Context() const { return d3dContext_.Get(); }
    IDXGIFactory2* DxgiFactory() const { return dxgiFactory_.Get(); }
    ID2D1Factory2* D2DFactory() const { return d2dFactory_.Get(); }
    ID2D1DeviceContext* D2DContext() const { return d2dContext_.Get(); }
    IDWriteFactory2* DWriteFactory() const { return dwriteFactory_.Get(); }
    IDCompositionDevice* DCompDevice() const { return dcompDevice_.Get(); }
    IWICImagingFactory* WicFactory() const { return wicFactory_.Get(); }

    bool CreateCompSurface(HWND hwnd, int width, int height, CompSurface& out);
    bool ResizeCompSurface(CompSurface& surf, int width, int height, float dpiScale = 1.0f);
    void DestroyCompSurface(CompSurface& surf);

    // Begins Direct2D drawing onto a CompSurface (sets DPI & clears to transparent)
    bool BeginDraw(CompSurface& surf);
    bool EndDraw(CompSurface& surf, bool commitDcomp = true);

    static float GetDpiScaleForWindow(HWND hwnd);
    static float GetPrimaryMonitorDpiScale();
    static void ApplyNativeGlassBackdrop(HWND hwnd, int cornerRadiusPx, bool darkMode, bool useAcrylic, bool isWin11);

private:
    ComPtr<ID3D11Device> d3dDevice_;
    ComPtr<ID3D11DeviceContext> d3dContext_;
    ComPtr<IDXGIFactory2> dxgiFactory_;
    ComPtr<ID2D1Factory2> d2dFactory_;
    ComPtr<ID2D1Device1> d2dDevice_;
    ComPtr<ID2D1DeviceContext> d2dContext_;
    ComPtr<IDWriteFactory2> dwriteFactory_;
    ComPtr<IDCompositionDevice> dcompDevice_;
    ComPtr<IWICImagingFactory> wicFactory_;
};

} // namespace lequ
