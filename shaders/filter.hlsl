// filter.hlsl
//
// Filtra una textura en coordenadas al azar y guarda el resultado. Solo lo usa --filter.

Texture2D<float4>          gTexture : register(t0);
SamplerState               gSampler : register(s0);
RWStructuredBuffer<float4> gOutput  : register(u0);

#define SIDE 512  // debe coincidir con filter.h

uint Hash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    // Sin redondeos, para que la CPU use las mismas coordenadas: u y v en [-1, 2), LOD en [-0.5, 6.5).
    const uint  n   = id.y * SIDE + id.x;
    const float u   = float(Hash(n * 3) % (3u << 20)) / 1048576.0 - 1.0;
    const float v   = float(Hash(n * 3 + 1) % (3u << 20)) / 1048576.0 - 1.0;
    const float lod = float(Hash(n * 3 + 2) % (7u << 16)) / 65536.0 - 0.5;
    gOutput[n] = gTexture.SampleLevel(gSampler, float2(u, v), lod);
}
