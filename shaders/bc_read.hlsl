// bc_read.hlsl
//
// Lee cada texel de una textura BC sin filtrar y guarda los bits que da la GPU. Solo lo usa --bc.

Texture2D<float4>         gTexture : register(t0);
RWStructuredBuffer<uint4> gOutput  : register(u0);

#define SIDE 2048  // debe coincidir con bc.h

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    gOutput[id.y * SIDE + id.x] = asuint(gTexture.Load(int3(id.xy, 0)));
}
