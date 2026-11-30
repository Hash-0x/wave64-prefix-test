// output.hlsl
//
// Escribe en cada píxel un color y una profundidad conocidos, para comparar la mezcla, la prueba de
// profundidad y los formatos de salida. Solo lo usa --output. Con -D VERTEX=1 es el vertex shader; con
// -D DEPTH=1, el pixel shader también escribe la profundidad; con -D RESOLVE=1, un color por muestra; con
// -D COMPOSE=1, lee el color de una textura.

cbuffer Constants : register(b0)
{
    uint gFlags;  // bits 0 a 7: pasada; 8 a 9: qué valores (0 rampa, 1 bits al azar, 2 al azar en [0, 1], 3 cero); 10: barrido
};

#if VERTEX
float4 main(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
}
#else
#define SIDE 512  // debe coincidir con output.h

uint Hash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

struct Out
{
    float4 color : SV_Target;
#if DEPTH
    float  depth : SV_Depth;
#endif
};

#if RESOLVE
// Valores que se guardan exactos: códigos de 8 bits (kind 0), los mismos en lineal (1) o múltiplos de 1/1024 (2).
float4 main(float4 pos : SV_Position, uint index : SV_SampleIndex) : SV_Target
{
    const uint  n = uint(pos.y) * SIDE + uint(pos.x), kind = (gFlags >> 8) & 3;
    const uint4 h = uint4(Hash(n * 64 + index * 4), Hash(n * 64 + index * 4 + 1), Hash(n * 64 + index * 4 + 2), Hash(n * 64 + index * 4 + 3));
    if (kind == 2) return float4(h & 1023) / 1024;
    const float4 v = float4(h & 255) / 255;
    if (kind == 0) return v;
    return float4(select(v.rgb <= 0.04045, v.rgb / 12.92, pow((v.rgb + 0.055) / 1.055, 2.4)), v.a);
}
#elif COMPOSE
Texture2D<float4> gTexture : register(t0);
SamplerState      gSampler : register(s0);

// Un píxel por texel. Con el bit 0, vuelve a codificar el color en sRGB.
float4 main(float4 pos : SV_Position) : SV_Target
{
    float4 v = gTexture.Sample(gSampler, pos.xy / SIDE);
    if (gFlags & 1) v.rgb = select(v.rgb <= 0.0031308, v.rgb * 12.92, 1.055 * pow(v.rgb, 1 / 2.4) - 0.055);
    return v;
}
#else
// Enteros y potencias de dos, para que la CPU use exactamente los mismos valores.
Out main(float4 pos : SV_Position)
{
    const uint n = uint(pos.y) * SIDE + uint(pos.x), pass = gFlags & 0xFF, kind = (gFlags >> 8) & 3;
    const uint4 h = uint4(Hash(n * 4 + (pass << 24)), Hash(n * 4 + 1 + (pass << 24)), Hash(n * 4 + 2 + (pass << 24)), Hash(n * 4 + 3 + (pass << 24)));
    Out o;
    if (kind == 0)      o.color = float4(float(n) * 1.25 / 262144 - 0.125, 1.125 - float(n) * 1.25 / 262144, float2(h.xy & 0xFFFFFF) / 16777216);
    else if (kind == 1) o.color = asfloat(h);
    else if (kind == 2) o.color = float4(h % 65537) / 65536;
    else                o.color = 0;
    // Barrido: todos los flotantes de 11 bits de mantisa, de 2^-14 a 1.
    if (gFlags & 0x400) o.color = asfloat(0x38800000u + min(n, 28672u) * 4096);
#if DEPTH
    // La mitad en 16 bits y la mitad con toda la mantisa, de 2^-8 a 1. La segunda pasada repite la
    // profundidad de la primera o se aparta muy poco.
    const uint d = Hash(n ^ 0x5bd1e995u);
    o.depth = (d >> 31) ? float((d & 0x7FFFFF) | 0x800000) / (1u << (24 + ((d >> 23) & 7))) : float(d & 0xFFFF) / 65536;
    if (pass > 0) o.depth = saturate(o.depth + (float((d >> 16) % 9) - 4) / (1u << (10 + (d >> 20) % 16)));
#endif
    return o;
}
#endif
#endif
