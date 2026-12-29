// Lequ OS Liquid Glass Live Wallpaper Shader (D3D11 SM 5.0)
// Supports QualityTier (0=Ultra-Eco, 1=Lite, 2=Balanced, 3=Ultra),
// WASAPI beat modulation, mouse refraction lens, and 8 water-ripple events.

cbuffer WallpaperCB : register(b0)
{
    float4 uResolutionAndTime; // xy = width, height; z = time (sec); w = waveSpeed
    float4 uMouseAndAudio;     // xy = norm mouse (0..1); z = bass (0..1); w = midHigh (0..1)
    float4 uColorA;            // primary tint
    float4 uColorB;            // secondary aurora
    float4 uColorC;            // highlight caustic
    float4 uBgBase;            // deep base color
    float4 uParams;            // x = qualityTier (0..3), y = chromaticEdge, z = refraction, w = blurSoftness
    float4 uRipples[8];        // xy = norm pos, z = ageSec (<0 inactive), w = strength
};

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint vid : SV_VertexID)
{
    // Fullscreen triangle without vertex buffer
    VSOut o;
    float2 p = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(p * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    o.uv = p;
    return o;
}

float hash21(float2 p)
{
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}

float2 rot2(float2 p, float a)
{
    float c = cos(a);
    float s = sin(a);
    return float2(p.x * c - p.y * s, p.x * s + p.y * c);
}

float fluidField(float2 p, float t, float tier)
{
    float v = 0.0f;
    // Fast cosine lattice interference (cheap on Intel HD, lush liquid caustics)
    float2 q = p;
    v += sin(q.x * 2.1f + t * 0.7f + cos(q.y * 1.7f - t * 0.45f));
    v += cos(q.y * 2.4f - t * 0.55f + sin(q.x * 1.9f + t * 0.6f)) * 0.85f;
    if (tier >= 1.5f)
    {
        q = rot2(q * 1.45f, 0.7f + t * 0.06f);
        v += sin(q.x * 2.3f - t * 0.8f + cos(q.y * 2.1f)) * 0.55f;
    }
    if (tier >= 2.5f)
    {
        q = rot2(q * 1.55f, -1.1f - t * 0.05f);
        v += cos(q.y * 2.7f + sin(q.x * 2.2f + t * 0.9f)) * 0.35f;
    }
    return v;
}

float3 sampleLiquidBase(float2 aspectUV, float t, float tier, float bass)
{
    float f1 = fluidField(aspectUV * 1.25f, t, tier);
    float f2 = fluidField(aspectUV * 0.9f + float2(f1 * 0.22f, -f1 * 0.18f), t * 0.85f + 3.1f, tier);

    float wA = saturate(0.5f + 0.5f * sin(f1 * 1.15f + 0.4f));
    float wB = saturate(0.5f + 0.5f * cos(f2 * 1.25f - 0.7f));
    float caustic = pow(saturate(1.0f - abs(sin(f1 + f2))), 4.0f);

    float3 col = lerp(uBgBase.rgb, uColorA.rgb, wA * 0.78f);
    col = lerp(col, uColorB.rgb, wB * 0.65f);
    col += uColorC.rgb * caustic * (0.28f + bass * 0.35f);
    return col;
}

float4 PSMain(VSOut input) : SV_Target
{
    float2 res = max(uResolutionAndTime.xy, float2(1.0f, 1.0f));
    float aspect = res.x / res.y;
    float t = uResolutionAndTime.z * max(uResolutionAndTime.w, 0.05f);
    float tier = uParams.x;
    float chrom = uParams.y;
    float refractAmt = uParams.z;
    float bass = uMouseAndAudio.z;
    float midHigh = uMouseAndAudio.w;

    float2 uv = input.uv;
    float2 p = (uv - 0.5f) * float2(aspect, 1.0f);
    float2 mouseP = (uMouseAndAudio.xy - 0.5f) * float2(aspect, 1.0f);

    // Cursor liquid lens distortion
    float2 toMouse = p - mouseP;
    float mDist = length(toMouse);
    float lensPull = exp(-mDist * mDist * 6.5f) * 0.065f * refractAmt;
    float2 offset = (mDist > 0.0001f) ? (toMouse / mDist) * (-lensPull) : float2(0.0f, 0.0f);

    // Interactive click water ripples
    float rippleGlow = 0.0f;
    if (tier >= 0.5f)
    {
        [unroll]
        for (int i = 0; i < 8; ++i)
        {
            float age = uRipples[i].z;
            if (age >= 0.0f && age < 1.8f)
            {
                float2 rp = (uRipples[i].xy - 0.5f) * float2(aspect, 1.0f);
                float2 d = p - rp;
                float dist = length(d);
                float radius = age * 0.75f;
                float ring = exp(-pow((dist - radius) * 18.0f, 2.0f)) * (1.0f - age / 1.8f) * uRipples[i].w;
                if (dist > 0.0001f)
                {
                    offset += (d / dist) * ring * 0.03f * refractAmt;
                }
                rippleGlow += ring * 0.45f;
            }
        }
    }

    // Floating refractive liquid-glass orbs (3 smooth SDF droplets)
    float orbSpecular = 0.0f;
    float orbRim = 0.0f;
    float2 orbCenters[3];
    orbCenters[0] = float2(sin(t * 0.23f) * 0.48f, cos(t * 0.19f) * 0.24f);
    orbCenters[1] = float2(cos(t * 0.17f + 2.1f) * 0.55f, sin(t * 0.25f + 1.0f) * 0.28f);
    orbCenters[2] = float2(sin(t * 0.13f + 4.0f) * 0.25f, cos(t * 0.21f + 3.0f) * 0.22f);
    float orbRadii[3] = { 0.24f + bass * 0.03f, 0.18f + midHigh * 0.025f, 0.14f };

    int orbCount = (tier < 0.5f) ? 1 : ((tier < 1.5f) ? 2 : 3);
    for (int k = 0; k < orbCount; ++k)
    {
        float2 od = p - orbCenters[k];
        float r = orbRadii[k];
        float d = length(od);
        if (d < r * 1.15f)
        {
            float inside = saturate(1.0f - d / r);
            float z = sqrt(max(0.0f, 1.0f - pow(d / r, 2.0f)));
            float3 norm = normalize(float3(od / r, z + 0.001f));
            // Bend UVs inside glass droplet
            offset -= norm.xy * inside * 0.09f * refractAmt;
            // Fresnel edge & top-left specular highlight
            float fresnel = pow(1.0f - saturate(norm.z), 3.0f);
            float spec = pow(saturate(dot(norm, normalize(float3(-0.45f, -0.55f, 0.7f)))), 18.0f);
            orbRim += fresnel * smoothstep(r * 1.05f, r * 0.72f, d) * 0.55f;
            orbSpecular += spec * smoothstep(r * 1.02f, r * 0.85f, d) * 0.55f;
        }
    }

    float2 sampleP = p + offset;
    float3 col;
    if (tier >= 1.5f && chrom > 0.01f)
    {
        // Subtle RGB chromatic dispersion near refractions
        float2 disp = offset * (0.28f * chrom);
        float rC = sampleLiquidBase(sampleP + disp, t, tier, bass).r;
        float gC = sampleLiquidBase(sampleP, t, tier, bass).g;
        float bC = sampleLiquidBase(sampleP - disp, t, tier, bass).b;
        col = float3(rC, gC, bC);
    }
    else
    {
        col = sampleLiquidBase(sampleP, t, tier, bass);
    }

    // Add glass orb rim & specular, cursor glow, and ripple caustics
    col += uColorC.rgb * orbRim;
    col += float3(1.0f, 1.0f, 1.0f) * orbSpecular;
    col += lerp(uColorB.rgb, float3(1.0f, 1.0f, 1.0f), 0.5f) * rippleGlow;
    col += uColorC.rgb * exp(-mDist * mDist * 14.0f) * (0.09f + midHigh * 0.08f);

    // Subtle film dither to eliminate 8-bit banding on gradients
    float dither = (hash21(uv * res + t) - 0.5f) / 255.0f;
    col = saturate(col + dither);

    return float4(col, 1.0f);
}
