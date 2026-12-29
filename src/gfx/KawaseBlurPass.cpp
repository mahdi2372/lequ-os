#include "KawaseBlurPass.hpp"
#include "vs_fullscreen.h"
#include "ps_kawase_down.h"
#include "ps_kawase_up.h"
#include <algorithm>

namespace lequ {

namespace {
struct alignas(16) KawaseCBData {
    float texelX, texelY, offset, pad0;
    float tint[4];
    float edge[4];
};
} // namespace

bool KawaseBlurPass::Init(ID3D11Device* dev) {
    dev_ = dev;
    if (!dev_) return false;

    if (FAILED(dev_->CreateVertexShader(g_vsFullscreen, sizeof(g_vsFullscreen), nullptr, &vs_))) return false;
    if (FAILED(dev_->CreatePixelShader(g_psKawaseDown, sizeof(g_psKawaseDown), nullptr, &psDown_))) return false;
    if (FAILED(dev_->CreatePixelShader(g_psKawaseUp, sizeof(g_psKawaseUp), nullptr, &psUp_))) return false;

    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof(KawaseCBData);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev_->CreateBuffer(&bd, nullptr, &cb_))) return false;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    if (FAILED(dev_->CreateSamplerState(&sd, &linearClamp_))) return false;

    return true;
}

void KawaseBlurPass::Shutdown() {
    levels_.clear();
    linearClamp_.Reset();
    cb_.Reset();
    psUp_.Reset();
    psDown_.Reset();
    vs_.Reset();
    dev_.Reset();
    cachedW_ = cachedH_ = cachedPasses_ = 0;
}

bool KawaseBlurPass::EnsureChain(ID3D11Device* dev, int srcW, int srcH, int passes) {
    passes = std::clamp(passes, 1, 4);
    if (cachedW_ == srcW && cachedH_ == srcH && cachedPasses_ == passes && !levels_.empty()) {
        return true;
    }
    levels_.clear();
    cachedW_ = srcW;
    cachedH_ = srcH;
    cachedPasses_ = passes;

    int w = std::max(8, srcW / 2);
    int h = std::max(8, srcH / 2);
    for (int i = 0; i < passes; ++i) {
        Level lvl{};
        lvl.w = w;
        lvl.h = h;

        D3D11_TEXTURE2D_DESC td{};
        td.Width = static_cast<UINT>(w);
        td.Height = static_cast<UINT>(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

        if (FAILED(dev->CreateTexture2D(&td, nullptr, &lvl.tex))) return false;
        if (FAILED(dev->CreateRenderTargetView(lvl.tex.Get(), nullptr, &lvl.rtv))) return false;
        if (FAILED(dev->CreateShaderResourceView(lvl.tex.Get(), nullptr, &lvl.srv))) return false;
        levels_.push_back(std::move(lvl));

        w = std::max(4, w / 2);
        h = std::max(4, h / 2);
    }
    return true;
}

ID3D11ShaderResourceView* KawaseBlurPass::Blur(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* srcSrv,
                                                 int srcWidth, int srcHeight, int passes) {
    if (!ctx || !srcSrv || !EnsureChain(dev_.Get(), srcWidth, srcHeight, passes)) return srcSrv;

    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs_.Get(), nullptr, 0);
    ctx->PSSetSamplers(0, 1, linearClamp_.GetAddressOf());
    ctx->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());

    auto updateCb = [&](int w, int h, float off) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(ctx->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            auto* d = reinterpret_cast<KawaseCBData*>(mapped.pData);
            d->texelX = 1.0f / static_cast<float>(std::max(1, w));
            d->texelY = 1.0f / static_cast<float>(std::max(1, h));
            d->offset = off;
            ctx->Unmap(cb_.Get(), 0);
        }
    };

    // Downsample cascade
    ctx->PSSetShader(psDown_.Get(), nullptr, 0);
    ID3D11ShaderResourceView* curSrv = srcSrv;
    int curW = srcWidth, curH = srcHeight;
    for (size_t i = 0; i < levels_.size(); ++i) {
        D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(levels_[i].w), static_cast<float>(levels_[i].h), 0, 1 };
        ctx->RSSetViewports(1, &vp);
        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
        ctx->OMSetRenderTargets(1, levels_[i].rtv.GetAddressOf(), nullptr);
        updateCb(curW, curH, 1.0f);
        ctx->PSSetShaderResources(0, 1, &curSrv);
        ctx->Draw(3, 0);
        curSrv = levels_[i].srv.Get();
        curW = levels_[i].w;
        curH = levels_[i].h;
    }

    // Upsample cascade back to level 0
    ctx->PSSetShader(psUp_.Get(), nullptr, 0);
    for (int i = static_cast<int>(levels_.size()) - 2; i >= 0; --i) {
        D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(levels_[i].w), static_cast<float>(levels_[i].h), 0, 1 };
        ctx->RSSetViewports(1, &vp);
        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
        ctx->OMSetRenderTargets(1, levels_[i].rtv.GetAddressOf(), nullptr);
        updateCb(levels_[i + 1].w, levels_[i + 1].h, 1.2f);
        ID3D11ShaderResourceView* src = levels_[i + 1].srv.Get();
        ctx->PSSetShaderResources(0, 1, &src);
        ctx->Draw(3, 0);
    }

    ID3D11ShaderResourceView* nullSrv = nullptr;
    ctx->PSSetShaderResources(0, 1, &nullSrv);
    return levels_[0].srv.Get();
}

} // namespace lequ
