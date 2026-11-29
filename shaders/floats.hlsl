// floats.hlsl
//
// WavePrefixSum, WaveActiveMin y WaveActiveMax de 64 lanes con floats.
//
// La suma de floats depende del orden y HLSL no fija el de WavePrefixSum, así que
// no hay un resultado bit a bit "correcto" que imitar. La traducción suma siempre
// en el mismo árbol: es determinista y la CPU puede reproducirla. Se calcula
// además en punto fijo, que no depende del orden.
//
// Con PHYSICAL: WavePrefixSum de la onda física, para ver qué orden usa el driver.
//
// Salida sin PHYSICAL: x = suma exclusiva (bits), y = mínimo (bits),
//                      z = máximo (bits), w = suma exclusiva en punto fijo.

RWStructuredBuffer<uint4> gOutput : register(u0);

#include "common.hlsli"

#if defined(PHYSICAL)

[numthreads(LOGICAL_WAVE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint idx    = groupId.x * LOGICAL_WAVE + gi;
    const uint waveId = WaveReadLaneFirst(gi);
    gOutput[idx] = uint4(asuint(WavePrefixSum(MakeFloat(idx))), WaveGetLaneIndex(),
                         WaveGetLaneCount(), waveId);
}

#else

groupshared float gsVal[GROUP_SIZE];
groupshared float gsScan[GROUP_SIZE];
groupshared int   gsFixed[GROUP_SIZE];
groupshared uint  gsMin[NUM_WAVES];
groupshared uint  gsMax[NUM_WAVES];

[numthreads(GROUP_SIZE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint  idx  = groupId.x * GROUP_SIZE + gi;
    const uint  wave = WaveOf(gi);
    const uint  lane = LaneOf(gi);
    const float x    = MakeFloat(idx);
    const int   fx   = int(round(x * 16384.0));  // |suma| < 2^30

    // Entero sin signo con el mismo orden que el float: permite atómicos exactos.
    const uint bits = asuint(x);
    const uint key  = (bits & 0x80000000u) ? ~bits : (bits | 0x80000000u);

    gsVal[gi] = x;
    if (lane == 0) { gsMin[wave] = 0xFFFFFFFFu; gsMax[wave] = 0; }
    GroupMemoryBarrierWithGroupSync();          // inicial

    InterlockedMin(gsMin[wave], key);
    InterlockedMax(gsMax[wave], key);
    gsFixed[gi] = fx;
    // Exclusiva desplazando la entrada. "Inclusiva menos propio" solo vale en
    // enteros: en floats añade otro redondeo.
    gsScan[gi] = (lane > 0) ? gsVal[gi - 1] : 0.0;
    GroupMemoryBarrierWithGroupSync();          // semilla

    [unroll]
    for (uint offset = 1; offset < LOGICAL_WAVE; offset <<= 1)
    {
        const bool  add = lane >= offset;
        const uint  src = add ? (gi - offset) : 0;
        precise const float sum = add ? (gsScan[gi] + gsScan[src]) : gsScan[gi];
        const int   isum = add ? (gsFixed[gi] + gsFixed[src]) : gsFixed[gi];

        GroupMemoryBarrierWithGroupSync();      // tras leer
        gsScan[gi]  = sum;
        gsFixed[gi] = isum;
        GroupMemoryBarrierWithGroupSync();      // tras escribir
    }

    const uint kmin = gsMin[wave];
    const uint kmax = gsMax[wave];
    const uint lo = (kmin & 0x80000000u) ? (kmin & 0x7FFFFFFFu) : ~kmin;
    const uint hi = (kmax & 0x80000000u) ? (kmax & 0x7FFFFFFFu) : ~kmax;
    gOutput[idx] = uint4(asuint(gsScan[gi]), lo, hi, uint(gsFixed[gi] - fx));
}

#endif
