// Independent equivalent of SuperTuxKart's motion_blur.frag and its depth helper.
// The fixture uses top-left coordinates in both textures and the matrix inputs.
Texture2D<float4> Color : register(t0);
Texture2D<float4> Depth : register(t1);
SamplerState ColorSampler : register(s0);
SamplerState DepthSampler : register(s1);
cbuffer Params : register(b0) {
    column_major float4x4 previousViewProjection;
    column_major float4x4 inverseProjection;
    column_major float4x4 inverseView;
    float2 screenSize;
    float2 center;
    float boost;
    float radius;
};
float4 stk_vs(uint i : SV_VertexID) : SV_Position {
    float2 p = float2((i << 1) & 2, i & 2);
    return float4(p * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 stk_reference(float4 position : SV_Position) : SV_Target {
    const float2 uv = position.xy / screenSize;
    const float depth = Depth.Sample(DepthSampler, uv).x;
    float4 view = float4(uv * 2 - 1, depth * 2 - 1, 1);
    view.xy *= float2(inverseProjection[0][0], inverseProjection[1][1]);
    view.zw = view.z * float2(inverseProjection[2][2], inverseProjection[3][2]) + view.w;
    view /= view.w;
    float4 old = mul(previousViewProjection, mul(inverseView, view));
    float2 prevUv = old.xy / old.w * .5 + .5;
    float2 stepUv = (uv - prevUv) * (max(0.0, length(uv - center) - radius) * boost / 8.0);
    float3 color = Color.Sample(ColorSampler, uv).rgb;
    float2 tap = uv - stepUv * 4;
    [unroll] for (int i = 1; i < 8; ++i) {
        color += Color.Sample(ColorSampler, tap).rgb;
        tap += stepUv;
    }
    return float4(color / 8, 1);
}
