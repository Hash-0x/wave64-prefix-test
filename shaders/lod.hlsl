// lod.hlsl
//
// Muestrea una textura en la que cada nivel vale su número, para ver qué LOD elige el hardware con unas
// derivadas dadas. Solo lo usa --lod.
//   (nada)     derivadas explícitas (SampleGrad)
//   -D AUTO=1  derivadas automáticas (Sample en compute, cs_6_6)

Texture2D<float4>          gTexture : register(t0);
SamplerState               gSampler : register(s0);
RWStructuredBuffer<float4> gOutput  : register(u0);

cbuffer Constants : register(b0)
{
    uint gStretch;  // 0: derivadas al azar; si no, texeles que abarca la derivada en x, con la de y en 1
};

#define SIDE 512   // deben coincidir con lod.h
#define SIZE 1024

uint Hash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

// Derivada en texeles, sin redondeos: dos enteros de 11 bits con signo por una potencia de dos.
float2 Gradient(uint seed)
{
    const uint  h = Hash(seed);
    const float2 v = float2(int2(h & 2047, (h >> 11) & 2047) - 1024);
    return v * (float(1u << ((h >> 22) % 13)) / 2048.0);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint   quad = (id.y >> 1) * SIDE + (id.x >> 1);  // las mismas derivadas en cada cuarteto
    const float2 dx = Gradient(quad * 2) / SIZE, dy = Gradient(quad * 2 + 1) / SIZE;
    const float2 uv = 0.5 + float(id.x & 1) * dx + float(id.y & 1) * dy;
#if AUTO
    const float lod = gTexture.Sample(gSampler, uv).x;
#else
    const float lod = gTexture.SampleGrad(gSampler, uv, dx, dy).x;
#endif
    float profile = 0;
#if !AUTO
    // Con gStretch, qué peso recibe la columna 512 según lo lejos que esté: de -32 a 32 texeles.
    if (gStretch > 0)
    {
        const float offset = (float((id.y * SIDE + id.x) & 4095) - 2048.0) / 64.0;
        profile = gTexture.SampleGrad(gSampler, float2((512.5 + offset) / SIZE, 0.5), float2(float(gStretch) / SIZE, 0), float2(0, 1.0 / SIZE)).x;
    }
#endif
    gOutput[id.y * SIDE + id.x] = float4(lod, profile, 0, 0);
}
