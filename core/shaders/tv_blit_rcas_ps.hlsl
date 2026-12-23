Texture2D<float4> gSourceTex   : register(t0);
Texture2D<float4> gCursorTex   : register(t1);
SamplerState      gLinearClamp : register(s0);

cbuffer BlitConstants : register(b0) {
    float2 gSourceSize;
    float2 gTargetSize;
    float  gRcasEnabled;
    float  gRcasSharpness;     // 0.0 (soft) .. 1.0 (sharp)
    float  gHdrOutput;         // 0.0 = sRGB, 1.0 = HDR10 (Rec.2020 + ST.2084 PQ)
    float  gHdrPaperWhiteNits;
    float4 gCursorRect;        // (u0, v0, uWidth, uHeight) in normalized UV
    float  gCursorVisible;
    float  gRotation;          // DXGI_MODE_ROTATION (1=Id, 2=90, 3=180, 4=270)
    float  gPad1;
    float  gPad2;
};

float2 DesktopToTexUv(float2 uv, float rot) {
    if (rot > 1.5f && rot < 2.5f) return float2(uv.y, 1.0f - uv.x);          // ROTATE90
    if (rot > 2.5f && rot < 3.5f) return float2(1.0f - uv.x, 1.0f - uv.y);   // ROTATE180
    if (rot > 3.5f)               return float2(1.0f - uv.y, uv.x);          // ROTATE270
    return uv;
}

float Luma709(float3 c) {
    return dot(c, float3(0.2126f, 0.7152f, 0.0722f));
}

// 4x4 separable weighted supersampling downscale (Tent-like weights: 0.18, 0.32, 0.32, 0.18)
// Prevents 1-pixel text strokes from dropping out under 3x~4x downscaling (e.g. 1920x1080 -> 512x256).
float3 SampleDownscaled(float2 deskUv, float2 uvPerDstPixel) {
    float2 ratio = uvPerDstPixel * gSourceSize;
    if (max(ratio.x, ratio.y) <= 1.35f) {
        return gSourceTex.SampleLevel(gLinearClamp, DesktopToTexUv(saturate(deskUv), gRotation), 0).rgb;
    }

    static const float kOffsets[4] = { -0.375f, -0.125f, 0.125f, 0.375f };
    static const float kWeights[4] = {  0.18f,   0.32f,  0.32f,  0.18f };

    float3 accum = float3(0.0f, 0.0f, 0.0f);
    [unroll]
    for (int y = 0; y < 4; ++y) {
        float wy = kWeights[y];
        float oy = kOffsets[y] * uvPerDstPixel.y;
        [unroll]
        for (int x = 0; x < 4; ++x) {
            float w = wy * kWeights[x];
            float2 sampleUv = saturate(deskUv + float2(kOffsets[x] * uvPerDstPixel.x, oy));
            accum += gSourceTex.SampleLevel(gLinearClamp, DesktopToTexUv(sampleUv, gRotation), 0).rgb * w;
        }
    }
    return accum;
}

// AMD FSR 1.0 RCAS-inspired 5-tap contrast-adaptive sharpening (ringing-free)
float3 SampleWithRcas(float2 deskUv, float2 uvPerDstPixel) {
    float3 e = SampleDownscaled(deskUv, uvPerDstPixel);
    if (gRcasEnabled < 0.5f || gRcasSharpness <= 0.001f) {
        return e;
    }

    float3 b = SampleDownscaled(deskUv + float2(0.0f, -uvPerDstPixel.y), uvPerDstPixel);
    float3 d = SampleDownscaled(deskUv + float2(-uvPerDstPixel.x, 0.0f), uvPerDstPixel);
    float3 f = SampleDownscaled(deskUv + float2( uvPerDstPixel.x, 0.0f), uvPerDstPixel);
    float3 h = SampleDownscaled(deskUv + float2(0.0f,  uvPerDstPixel.y), uvPerDstPixel);

    float bL = Luma709(b);
    float dL = Luma709(d);
    float eL = Luma709(e);
    float fL = Luma709(f);
    float hL = Luma709(h);

    float min4 = min(min(bL, dL), min(fL, hL));
    float max4 = max(max(bL, dL), max(fL, hL));
    float minL = min(min4, eL);
    float maxL = max(max4, eL);

    float peak = lerp(8.0f, 4.0f, saturate(gRcasSharpness));
    float hitMin = minL / max(4.0f * maxL, 1e-4f);
    float hitMax = (1.0f - maxL) / max(4.0f * minL - 4.0f, -1e-4f);
    float lobe = max(-hitMin, hitMax);
    float w = max(-1.0f / peak, min(lobe, 0.0f)) * saturate(gRcasSharpness);

    float3 sum = b + d + f + h;
    return saturate((e + w * sum) / max(1.0f + 4.0f * w, 1e-4f));
}

float3 SrgbToLinear(float3 srgb) {
    float3 lo = srgb / 12.92f;
    float3 hi = pow(max((srgb + 0.055f) / 1.055f, 0.0f), 2.4f);
    return lerp(lo, hi, step(0.04045f, srgb));
}

float3 Rec709ToRec2020(float3 c) {
    const float3x3 m = float3x3(
        0.6274040f, 0.3292820f, 0.0433136f,
        0.0690970f, 0.9195400f, 0.0113612f,
        0.0163916f, 0.0880132f, 0.8955950f
    );
    return mul(m, c);
}

float3 LinearToSt2084Pq(float3 linearNits) {
    const float m1 = 2610.0f / 16384.0f;
    const float m2 = (2523.0f / 4096.0f) * 128.0f;
    const float c1 = 3424.0f / 4096.0f;
    const float c2 = (2413.0f / 4096.0f) * 32.0f;
    const float c3 = (2392.0f / 4096.0f) * 32.0f;

    float3 y = saturate(linearNits / 10000.0f);
    float3 ym = pow(y, m1);
    return pow(saturate((c1 + c2 * ym) / (1.0f + c3 * ym)), m2);
}

struct PSIn {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

float4 main(PSIn input) : SV_Target {
    // 0. Aspect-preserving pillarbox/letterbox mapping into logical desktop UV
    float2 deskUv = input.uv;
    float2 uvPerDstPixel = 1.0f / max(gTargetSize, float2(1.0f, 1.0f));
    float srcAspect = gSourceSize.x / max(gSourceSize.y, 1.0f);
    float dstAspect = gTargetSize.x / max(gTargetSize.y, 1.0f);
    if (abs(srcAspect - dstAspect) > 0.02f) {
        if (srcAspect < dstAspect) {
            float scaleX = dstAspect / srcAspect;
            deskUv.x = (input.uv.x - 0.5f) * scaleX + 0.5f;
            uvPerDstPixel.x *= scaleX;
        } else {
            float scaleY = srcAspect / dstAspect;
            deskUv.y = (input.uv.y - 0.5f) * scaleY + 0.5f;
            uvPerDstPixel.y *= scaleY;
        }
        if (any(deskUv < 0.0f) || any(deskUv > 1.0f)) {
            return float4(0.02f, 0.025f, 0.035f, 1.0f);
        }
    }

    // 1. 4x4 supersampled downscale + optional FSR RCAS sharpening
    float3 color = SampleWithRcas(deskUv, uvPerDstPixel);

    // 2. OS hardware cursor overlay compositing
    if (gCursorVisible > 0.5f && gCursorRect.z > 0.0f && gCursorRect.w > 0.0f) {
        float2 cuv = (deskUv - gCursorRect.xy) / gCursorRect.zw;
        if (all(cuv >= 0.0f) && all(cuv <= 1.0f)) {
            float4 cur = gCursorTex.SampleLevel(gLinearClamp, cuv, 0);
            color = lerp(color, cur.rgb, cur.a);
        }
    }

    // 3. Output color space conversion (sRGB passthrough or HDR10 PQ)
    if (gHdrOutput > 0.5f) {
        float3 lin709  = SrgbToLinear(color);
        float3 lin2020 = Rec709ToRec2020(lin709) * gHdrPaperWhiteNits;
        color = LinearToSt2084Pq(lin2020);
    }

    return float4(color, 1.0f);
}
