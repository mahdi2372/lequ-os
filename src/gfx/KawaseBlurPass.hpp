#pragma once
#include "D3DContext.hpp"
#include <vector>

namespace lequ {

// Low-end friendly multi-level Dual Kawase Blur pass on D3D11 textures
class KawaseBlurPass {
public:
    bool Init(ID3D11Device* dev);
    void Shutdown();

    // Blurs srcSrv into internal mip chain and returns final blurred SRV
    ID3D11ShaderResourceView* Blur(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* srcSrv,
                                   int srcWidth, int srcHeight, int passes);

private:
    struct Level {
        int w = 0, h = 0;
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11ShaderResourceView> srv;
    };

    bool EnsureChain(ID3D11Device* dev, int srcW, int srcH, int passes);

    ComPtr<ID3D11Device> dev_;
    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> psDown_;
    ComPtr<ID3D11PixelShader> psUp_;
    ComPtr<ID3D11Buffer> cb_;
    ComPtr<ID3D11SamplerState> linearClamp_;
    std::vector<Level> levels_;
    int cachedW_ = 0, cachedH_ = 0, cachedPasses_ = 0;
};

} // namespace lequ
