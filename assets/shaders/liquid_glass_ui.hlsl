// Lequ OS Dual-Pass Kawase Blur & Liquid Glass UI Surface Shaders (SM 5.0)

Texture2D gTex0 : register(t0);
SamplerState gLinearClamp : register(s0);

cbuffer KawaseCB : register(b0)
{
    float4 uTexelAndOffset; // xy = 1/width, 1/height; z = offset; w = unused
    float4 uGlassTint;      // rgb = tint, a = opacity
    float4 uGlassEdge;      // x = cornerRadiusPx, y = borderPx, z = widthPx, w = heightPx
};

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint vid : SV_VertexID)
{
    VSOut o;
    float2 p = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(p * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    o.uv = p;
    return o;
}

float4 PSKawaseDown(VSOut input) : SV_Target
{
    float2 halfpx = uTexelAndOffset.xy * (0.5f + uTexelAndOffset.z);
    float2 uv = input.uv;
    float4 sum = gTex0.Sample(gLinearClamp, uv) * 4.0f;
    sum += gTex0.Sample(gLinearClamp, uv - halfpx);
    sum += gTex0.Sample(gLinearClamp, uv + halfpx);
    sum += gTex0.Sample(gLinearClamp, uv + float2(halfpx.x, -halfpx.y));
    sum += gTex0.Sample(gLinearClamp, uv - float2(halfpx.x, -halfpx.y));
    return sum * 0.125f;
}

float4 PSKawaseUp(VSOut input) : SV_Target
{
    float2 halfpx = uTexelAndOffset.xy * (0.5f + uTexelAndOffset.z);
    float2 uv = input.uv;
    float4 sum = gTex0.Sample(gLinearClamp, uv + float2(-halfpx.x * 2.0f, 0.0f));
    sum += gTex0.Sample(gLinearClamp, uv + float2(-halfpx.x, halfpx.y)) * 2.0f;
    sum += gTex0.Sample(gLinearClamp, uv + float2(0.0f, halfpx.y * 2.0f));
    sum += gTex0.Sample(gLinearClamp, uv + float2(halfpx.x, halfpx.y)) * 2.0f;
    sum += gTex0.Sample(gLinearClamp, uv + float2(halfpx.x * 2.0f, 0.0f));
    sum += gTex0.Sample(gLinearClamp, uv + float2(halfpx.x, -halfpx.y)) * 2.0f;
    sum += gTex0.Sample(gLinearClamp, uv + float2(0.0f, -halfpx.y * 2.0f));
    sum += gTex0.Sample(gLinearClamp, uv + float2(-halfpx.x, -halfpx.y)) * 2.0f;
    return sum / 12.0f;
}

float4 PSBlit(VSOut input) : SV_Target
{
    return float4(gTex0.Sample(gLinearClamp, input.uv).rgb, 1.0f);
}
