// cache.hlsl
//
// Lee una textura con tres samplers fijos: sin filtrar, lineal y trilineal. Solo lo usa --cache. Con
// -D COMPUTE=1 es un compute shader; con -D MESH=1, el mesh shader de un triángulo que tapa la imagen; si no, un
// pixel shader. Con -D BIG=N hace además 3N lecturas que no cambian el resultado.

Texture2D<float> gTexture : register(t0);
SamplerState     gPoint : register(s0);
SamplerState     gLinear : register(s1);
SamplerState     gTrilinear : register(s2);

float3 Sample()
{
    const float2 uv = float2(0.375, 0.5);  // a un cuarto del camino entre los dos texeles
    float3 r = float3(gTexture.SampleLevel(gPoint, uv, 0.25), gTexture.SampleLevel(gLinear, uv, 0.25), gTexture.SampleLevel(gTrilinear, uv, 0.25));
#if BIG
    float  sum = 0;
    float2 at  = uv;
    [unroll]
    for (uint i = 0; i < BIG; ++i) {
        const float3 v = float3(gTexture.SampleLevel(gPoint, at, i % 3), gTexture.SampleLevel(gLinear, at, i % 5 * 0.25), gTexture.SampleLevel(gTrilinear, at, i % 7 * 0.25));
        sum = sum * 0.5 + dot(v, float3(1, i % 4, 0.25 * (i % 9)));
        at  = frac(at * 1.5 + sum * 0.125 + float2(0.1, 0.3));
    }
    if (sum == 123456.75) r.x += 1;  // no llega nunca, pero el compilador no lo sabe
#endif
    return r;
}

#if COMPUTE
RWByteAddressBuffer gOut : register(u0);

[numthreads(1, 1, 1)]
void main()
{
    gOut.Store3(0, asuint(Sample()));
}
#elif MESH
struct Vertex {
    float4 pos : SV_Position;
};

[outputtopology("triangle")]
[numthreads(1, 1, 1)]
void main(out vertices Vertex v[3], out indices uint3 t[1])
{
    SetMeshOutputCounts(3, 1);
    for (uint i = 0; i < 3; ++i) v[i].pos = float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0, 1);
    t[0] = uint3(0, 1, 2);
}
#else
float4 main(float4 pos : SV_Position) : SV_Target
{
    return float4(Sample(), 1);
}
#endif
