struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

// Vertex-buffer-less fullscreen triangle (SV_VertexID = 0, 1, 2)
VSOut main(uint vertexId : SV_VertexID) {
    VSOut o;
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    o.uv  = uv;
    o.pos = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
    return o;
}
