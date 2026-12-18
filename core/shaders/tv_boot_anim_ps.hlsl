cbuffer AnimConstants : register(b0) {
    float gState;      // 0 = NO_SIGNAL, 1 = BOOTING, 3 = SHUTTING_DOWN
    float gProgress;   // 0.0 .. 1.0
    float gTimeSec;
    float gAspect;
};

struct PSIn {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

float Hash21(float2 p) {
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

float SdBox(float2 p, float2 b) {
    float2 d = abs(p) - b;
    return length(max(d, 0.0f)) + min(max(d.x, d.y), 0.0f);
}

float4 main(PSIn input) : SV_Target {
    float2 uv = input.uv;
    float2 p  = uv * 2.0f - 1.0f;
    p.x *= gAspect;

    // Subtle CRT/LCD scanline texture
    float scan = 0.94f + 0.06f * sin(uv.y * 720.0f * 3.14159f);

    if (gState < 0.5f) {
        // NO_SIGNAL: deep navy idle TV screen with faint static + HDMI badge bar
        float grain = (Hash21(floor(uv * float2(320.0f, 180.0f)) + gTimeSec * 3.0f) - 0.5f) * 0.045f;
        float vignette = 1.0f - 0.35f * dot(p * 0.55f, p * 0.55f);
        float3 bg = float3(0.03f, 0.05f, 0.10f) * vignette + grain;

        // Floating rounded status bar ("HDMI 2 / NO SIGNAL" placeholder visual)
        float2 drift = float2(sin(gTimeSec * 0.45f) * 0.12f, cos(gTimeSec * 0.31f) * 0.06f);
        float dBox = SdBox(p - drift, float2(0.46f, 0.13f));
        float border = smoothstep(0.012f, 0.0f, abs(dBox));
        float fill   = smoothstep(0.005f, -0.005f, dBox);
        bg = lerp(bg, float3(0.07f, 0.11f, 0.20f), fill * 0.85f);
        bg += float3(0.22f, 0.54f, 0.98f) * border * 0.9f;

        // Pulsing power LED dot inside box
        float pulse = 0.55f + 0.45f * sin(gTimeSec * 2.8f);
        float dDot = length((p - drift) - float2(-0.32f, 0.0f)) - 0.025f;
        float dotMask = smoothstep(0.008f, 0.0f, dDot);
        bg = lerp(bg, float3(0.25f, 0.72f, 1.0f) * pulse, dotMask);

        // Simple signal bars inside box
        for (int i = 0; i < 6; ++i) {
            float bx = -0.18f + i * 0.085f;
            float dBar = SdBox((p - drift) - float2(bx, 0.0f), float2(0.022f, 0.018f + (i % 3) * 0.012f));
            float barMask = smoothstep(0.004f, 0.0f, dBar);
            bg = lerp(bg, float3(0.75f, 0.86f, 1.0f) * (0.45f + 0.55f * (i / 5.0f)), barMask * 0.8f);
        }

        return float4(saturate(bg * scan), 1.0f);
    }

    if (gState < 1.5f) {
        // BOOTING: disguised loading BIOS/OS boot screen with glowing ring + progress bar
        float t = saturate(gProgress);
        float3 bg = float3(0.02f, 0.03f, 0.06f);
        float r = length(p - float2(0.0f, 0.10f));

        // Central SantosDesk OS emblem ring
        float ring = smoothstep(0.018f, 0.002f, abs(r - 0.22f));
        float angle = atan2(p.y - 0.10f, p.x);
        float spinner = 0.35f + 0.65f * smoothstep(-0.2f, 1.0f, sin(angle - gTimeSec * 5.2f));
        bg += float3(0.20f, 0.62f, 1.0f) * ring * spinner;

        // Inner pulse core
        float core = exp(-r * r * 35.0f) * (0.35f + 0.25f * sin(gTimeSec * 6.0f));
        bg += float3(0.18f, 0.48f, 0.92f) * core;

        // Progress bar track + fill
        float2 barCenter = float2(0.0f, -0.34f);
        float2 barHalf = float2(0.56f, 0.022f);
        float dTrack = SdBox(p - barCenter, barHalf);
        float trackMask = smoothstep(0.006f, 0.0f, dTrack);
        bg = lerp(bg, float3(0.10f, 0.15f, 0.26f), trackMask);

        float fillWidth = max(0.001f, barHalf.x * 2.0f * t);
        float2 fillCenter = float2(-barHalf.x + fillWidth * 0.5f, barCenter.y);
        float dFill = SdBox(p - fillCenter, float2(fillWidth * 0.5f, barHalf.y * 0.72f));
        float fillMask = smoothstep(0.004f, 0.0f, dFill);
        bg = lerp(bg, float3(0.28f, 0.72f, 1.0f), fillMask);

        // Quick BIOS flash-in on first 10%
        float fadeIn = smoothstep(0.0f, 0.12f, t);
        return float4(saturate(bg * fadeIn * scan), 1.0f);
    }

    // SHUTTING_DOWN: sleek CRT/LCD collapse line + fade to black
    float t = saturate(gProgress);
    float collapseY = lerp(1.0f, 0.008f, smoothstep(0.0f, 0.65f, t));
    float collapseX = lerp(1.0f, 0.01f,  smoothstep(0.58f, 0.95f, t));
    float inLineY = smoothstep(collapseY + 0.02f, collapseY - 0.01f, abs(uv.y * 2.0f - 1.0f));
    float inLineX = smoothstep(collapseX + 0.02f, collapseX - 0.01f, abs(uv.x * 2.0f - 1.0f));
    float brightness = (1.0f - smoothstep(0.75f, 1.0f, t));

    float3 col = float3(0.25f, 0.55f, 0.95f) * (1.0f - t) + float3(1.0f, 1.0f, 1.0f) * smoothstep(0.35f, 0.7f, t);
    float3 outColor = col * inLineY * inLineX * brightness;
    return float4(saturate(outColor), 1.0f);
}
