// stream_read.hlsl
//
// Lee 16 capas (64 MB) de la textura de streaming y suma cada tesela de 64 KB, para que
// la CPU compruebe qué contenido veía la GPU en ese fotograma. Solo lo usa --stream.

Texture2DArray<uint4>    gTexture : register(t0);
RWStructuredBuffer<uint> gSums    : register(u0);

cbuffer Constants : register(b0)
{
    uint gFirstSlice;
};

#define SLICES       64
#define TILE         128
#define TILES_PER_ROW 8

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint4 c     = gTexture.Load(int4(id.xy, (gFirstSlice + id.z) % SLICES, 0));
    const uint  word  = c.r | (c.g << 8) | (c.b << 16) | (c.a << 24);
    const uint  local = (id.y % TILE) * TILE + id.x % TILE;
    const uint  tile  = id.z * TILES_PER_ROW * TILES_PER_ROW + (id.y / TILE) * TILES_PER_ROW + id.x / TILE;

    // Cada grupo de 16 x 16 cae entero en una tesela. Debe coincidir con TileSum en streaming.h.
    const uint sum = WaveActiveSum(word ^ (local * 0x9E3779B1u));
    if (WaveIsFirstLane()) InterlockedAdd(gSums[tile], sum);
}
