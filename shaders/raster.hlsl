// raster.hlsl
//
// Dibuja triángulos y guarda, por píxel, qué se dibujó y con qué valores interpolados. Solo lo usa
// --raster. Con -D VERTEX=1 es el vertex shader; sin nada, el pixel shader.

struct Pixel
{
    uint  count, prim, coverage;
    float a, b, z, w, dbdx, dbdy;
};
RWStructuredBuffer<Pixel> gPixels : register(u0);

cbuffer Constants : register(b0)
{
    uint gFlags;  // bits 0 a 7: semilla; 8: malla; 9: vértices en 1/1024 de píxel; 10: recorte; 11: muy grandes; 12: líneas
};

struct Varyings
{
    float4               pos : SV_Position;
    float                a   : A;
    noperspective float  b   : B;
};

#if VERTEX
#define CELLS     32   // deben coincidir con raster.h
#define MESH      64
#define SUBPIXELS 1024

uint Hash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

// Todo son enteros y potencias de dos, para que no haya redondeos antes del rasterizador.
Varyings main(uint id : SV_VertexID)
{
    const uint seed = (gFlags & 0xFF) << 20;
    uint2 p;  // en 1/1024 de píxel
    uint  h;
    if (gFlags & 0x100)
    {
        // Malla: una rejilla de 16 píxeles con los vértices movidos hasta 4, para que no se pliegue.
        const uint  quad = id / 6, corner = id % 6;
        const uint2 at = uint2(quad % MESH, quad / MESH) + uint2(corner == 1 || corner == 2 || corner == 4, corner >= 2 && corner != 3 ? 1 : 0);
        h = Hash(seed + at.y * (MESH + 1) + at.x);
        int2 move = int2(h & 8191, (h >> 13) & 8191) - 4096;
        if ((at.x + at.y) % 4 == 0) move &= ~(SUBPIXELS / 2 - 1);  // algunos, en medios píxeles
        if (at.x == 0 || at.x == MESH) move.x = 0;
        if (at.y == 0 || at.y == MESH) move.y = 0;
        p = uint2(int2(at * 16 * SUBPIXELS) + move);
    }
    else
    {
        // Un triángulo (o una línea) al azar en cada casilla de 32 x 32 píxeles.
        const uint cell = id / (gFlags & 0x1000 ? 2 : 3);
        h = Hash(seed + id);
        p = uint2(cell % CELLS, cell / CELLS) * 32 * SUBPIXELS + uint2(h & 32767, (h >> 15) & 32767);
        // Uno de cada cuatro, con los vértices en medios píxeles: los bordes caen en los centros.
        if (cell % 4 == 0) p &= ~(SUBPIXELS / 2 - 1);
    }
    if (!(gFlags & 0x200)) p &= ~3u;  // a 1/256 de píxel

    // Muy por fuera de la pantalla: de -4096 a 4096 píxeles.
    if (gFlags & 0x800) p = uint2(int2(h, Hash(h)) & 0x7FFFFC) - 4096 * SUBPIXELS;

    const uint g = Hash(h ^ 0x9E3779B9u);
    float w = float(1u << (g & 3)) / 2;  // 0.5, 1, 2 o 4
    float z = float((g >> 2) & 0xFFFF) / 65536;
    if (gFlags & 0x400)
    {
        // Recorte: de -512 a 1535 píxeles, z de -0.5 a 1.5 y, a veces, detrás de la cámara.
        p = uint2(int2(h, Hash(h)) & 0x1FFFFC) - 512 * SUBPIXELS;
        z = z * 2 - 0.5;
        if ((g >> 18) % 4 == 0) w = -w;
    }
    Varyings v;
    v.pos = float4(float(int(p.x)) / 524288 - 1, 1 - float(int(p.y)) / 524288, z, 1) * w;
    v.a = float(Hash(g) & 0xFFFF) / 65536;
    v.b = float(Hash(g) >> 16) / 65536;
    return v;
}
#else
#define SIDE 1024

void main(Varyings v, uint prim : SV_PrimitiveID, uint coverage : SV_Coverage)
{
    const uint at = uint(v.pos.y) * SIDE + uint(v.pos.x);
    uint before;
    InterlockedAdd(gPixels[at].count, 1, before);
    gPixels[at].prim     = prim;
    gPixels[at].coverage = coverage;
    gPixels[at].a        = v.a;
    gPixels[at].b        = v.b;
    gPixels[at].z        = v.pos.z;
    gPixels[at].w        = v.pos.w;
    gPixels[at].dbdx     = ddx(v.b);
    gPixels[at].dbdy     = ddy(v.b);
}
#endif
