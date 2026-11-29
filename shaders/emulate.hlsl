// emulate.hlsl
//
// Muestrea una textura con filtro bilineal de varias formas, para medir cuánto cuesta imitar en el
// shader a otra GPU. Solo lo usa --emulate.
//   (nada)          el hardware decodifica y filtra
//   -D FILTER=1     el hardware decodifica; el shader filtra
//   -D DECODE=1     el shader decodifica BC1 (fórmula de NVIDIA) y filtra
//   -D DECODE=2     igual, con la fórmula de AMD
//   -D EMPTY=1      solo calcula las coordenadas

#if DECODE
Texture2D<uint2>  gTexture : register(t0);  // los bloques BC1, sin decodificar
#else
Texture2D<float4> gTexture : register(t0);
#endif
SamplerState              gSampler : register(s0);
RWStructuredBuffer<uint4> gOutput  : register(u0);

cbuffer Constants : register(b0)
{
    uint gFlags;  // bits 0 a 7: muestras por hilo; 8: coordenadas al azar; 16 a 23: log2 del lado de la textura
};

#define OUTPUT_SIDE 1024  // deben coincidir con emulate.h
#define SIZE        (1u << (gFlags >> 16))
#define FIXED       1024  // subdivisiones de un texel

uint Hash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

// Valor de 16 bits de cada canal de un texel.
uint4 Fetch(uint2 t)
{
#if DECODE
    const uint2 block = gTexture.Load(int3(t >> 2, 0));
    const uint  code  = (block.y >> (2 * ((t.y & 3) * 4 + (t.x & 3)))) & 3;
    const uint  c0 = block.x & 0xFFFF, c1 = block.x >> 16;
    const bool  four = c0 > c1;
    if (code == 3 && !four) return 0;
    int3 a = int3(c0 >> 11, (c0 >> 5) & 63, c0 & 31);
    int3 b = int3(c1 >> 11, (c1 >> 5) & 63, c1 & 31);
    if (code == 1 || code == 3) { const int3 s = a; a = b; b = s; }
    const int3 x = int3((a.r << 3) | (a.r >> 2), (a.g << 2) | (a.g >> 4), (a.b << 3) | (a.b >> 2));
    const int3 y = int3((b.r << 3) | (b.r >> 2), (b.g << 2) | (b.g >> 4), (b.b << 3) | (b.b >> 2));
    int3 v = x;
    if (code >= 2)
    {
#if DECODE == 2
        v = four ? (x * 43 + y * 21 + 32) >> 6 : (x + y + 1) >> 1;
#else
        v = four ? (2 * a + b) * 22 / 8 : (a + b) * 33 / 8;
        v.g = (256 * x.g + (y.g - x.g) / 4 + 128 + (y.g - x.g) * (four ? 80 : 128)) / 256;
#endif
    }
    return uint4(v, 255) * 257;
#else
    return uint4(round(gTexture.Load(int3(t, 0)) * 255.0)) * 257;
#endif
}

uint4 Sample(uint2 p)
{
#if EMPTY
    return uint4(p, p);
#elif FILTER || DECODE
    // Los pesos de la RTX 4070 SUPER (filter.h): 8 bits y suman 256. En texturas de más de 4096
    // trunca la coordenada a 1/256 de texel en vez de redondearla.
    if (SIZE > 4096) p &= ~3u;
    const int2  q = (int2(p) - FIXED / 2 + 2) >> 2;
    const uint2 f = uint2(q & 255);
    const uint2 t0 = uint2(q >> 8) & (SIZE - 1), t1 = (t0 + 1) & (SIZE - 1);
    const uint  w = (f.x * f.y + 128) >> 8;
    return (Fetch(t0) * (256 - f.x - f.y + w) + Fetch(uint2(t1.x, t0.y)) * (f.x - w) +
            Fetch(uint2(t0.x, t1.y)) * (f.y - w) + Fetch(t1) * w + 128) >> 8;
#else
    const float2 uv = float2(p) / float(SIZE * FIXED);
    return uint4(round(gTexture.SampleLevel(gSampler, uv, 0) * 65535.0));
#endif
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint n = id.y * OUTPUT_SIDE + id.x;
    uint4 sum = 0;
    for (uint i = 0; i < (gFlags & 0xFF); ++i)
    {
        uint2 p = uint2(id.x * 1403 + i * 2731, id.y * 1403 + i * 1789);
        if (gFlags & 0x100) p = uint2(Hash(n * 32 + i * 2), Hash(n * 32 + i * 2 + 1));
        sum += Sample(p & (SIZE * FIXED - 1));
    }
    gOutput[n] = sum;
}
