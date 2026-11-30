// cache.hlsl
//
// Lee una textura con tres samplers fijos: sin filtrar, lineal y trilineal. Solo lo usa --cache. Con
// -D COMPUTE=1 es un compute shader; si no, un pixel shader.

Texture2D<float> gTexture : register(t0);
SamplerState     gPoint : register(s0);
SamplerState     gLinear : register(s1);
SamplerState     gTrilinear : register(s2);

float3 Sample()
{
    const float2 uv = float2(0.375, 0.5);  // a un cuarto del camino entre los dos texeles
    return float3(gTexture.SampleLevel(gPoint, uv, 0.25), gTexture.SampleLevel(gLinear, uv, 0.25), gTexture.SampleLevel(gTrilinear, uv, 0.25));
}

#if COMPUTE
RWByteAddressBuffer gOut : register(u0);

[numthreads(1, 1, 1)]
void main()
{
    gOut.Store3(0, asuint(Sample()));
}
#else
float4 main(float4 pos : SV_Position) : SV_Target
{
    return float4(Sample(), 1);
}
#endif
