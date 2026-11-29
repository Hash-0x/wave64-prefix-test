// float_divergence.hlsl
//
// Sumas y mínimos de floats DENTRO de flujo divergente. Programa original:
//
//   if (TakesBranch(...)) {
//       acc = WavePrefixSum(x);  mn = WaveActiveMin(x);   // solo esta rama
//       for (uint i = 0; i < trips; ++i) {                // vueltas distintas por lane
//           acc += WavePrefixSum(x);                      // solo las que siguen
//           if (acc < mn || (asuint(acc) & 7) == i + 1) break;
//       }
//   } else {
//       acc = WavePrefixSum(x);  mn = WaveActiveMin(x);   // solo la otra rama
//   }
//
// La segunda condición mira los últimos bits: un solo redondeo distinto cambia el
// flujo. Con los datos exactos el orden no influye.
//
// Con NESTED, el cuerpo del bucle es otro bucle divergente (ver la versión
// PHYSICAL): sus vueltas y su salida dependen de los bits de acc, y al terminar
// todas las lanes del bucle externo comparten un mínimo.
//
// Las lanes inactivas aportan 0 a las sumas (x + 0 == x sin redondeo) y no votan
// en el mínimo, así que el árbol de sumas es el mismo sea cual sea la máscara.
//
// Salida sin PHYSICAL: x = acc (bits), y = mn (bits), z = lane lógica, w = 0xC0DE.

#include "common.hlsli"

RWStructuredBuffer<uint4> gOutput : register(u0);

uint Trips(uint idx) { return Hash(idx + 0x9E3779B9u) & 7; }

#if defined(PHYSICAL)

[numthreads(LOGICAL_WAVE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint  idx    = groupId.x * LOGICAL_WAVE + gi;
    const float x      = MakeFloat(idx);
    const uint  trips  = Trips(idx);
    const uint  waveId = WaveReadLaneFirst(gi);

    precise float acc;
    if (TakesBranch(groupId.x / 2, gi, trips))
    {
        acc = WavePrefixSum(x);
        const float mn = WaveActiveMin(x);
        for (uint i = 0; i < trips; ++i)
        {
#if defined(NESTED)
            const uint laps = (asuint(acc) + gi) & 3;
            for (uint j = 0; j < laps; ++j)
            {
                acc += WavePrefixSum(x);
                if ((asuint(acc) & 7) == j + 1) break;
            }
            acc += WaveActiveMin(x);            // otra vez todas las del bucle externo
#else
            acc += WavePrefixSum(x);
#endif
            if (acc < mn || (asuint(acc) & 7) == i + 1) break;
        }
    }
    else
    {
        acc = WavePrefixSum(x);
    }
    gOutput[idx] = uint4(asuint(acc), WaveGetLaneIndex(), WaveGetLaneCount(), waveId);
}

#else

groupshared float gsVal[GROUP_SIZE];
groupshared float gsScan[GROUP_SIZE];
groupshared uint  gsMin[NUM_WAVES];
groupshared uint  gsAny;  // de todo el grupo: solo así la salida del bucle es uniforme

float EmuPrefixSum(uint gi, uint lane, float x)
{
    gsVal[gi] = x;
    GroupMemoryBarrierWithGroupSync();          // scan: inicial
    gsScan[gi] = (lane > 0) ? gsVal[gi - 1] : 0.0;
    GroupMemoryBarrierWithGroupSync();          // scan: semilla

    [unroll]
    for (uint offset = 1; offset < LOGICAL_WAVE; offset <<= 1)
    {
        const bool add = lane >= offset;
        precise const float sum = add ? (gsScan[gi] + gsScan[gi - offset]) : gsScan[gi];

        GroupMemoryBarrierWithGroupSync();      // scan: tras leer
        gsScan[gi] = sum;
        GroupMemoryBarrierWithGroupSync();      // scan: tras escribir
    }
    return gsScan[gi];
}

float EmuActiveMin(uint wave, uint lane, float x, bool active)
{
    const uint bits = asuint(x);
    const uint key  = (bits & 0x80000000u) ? ~bits : (bits | 0x80000000u);
    if (lane == 0) gsMin[wave] = 0xFFFFFFFFu;
    GroupMemoryBarrierWithGroupSync();          // min: tras limpiar
    if (active) InterlockedMin(gsMin[wave], key);
    GroupMemoryBarrierWithGroupSync();          // min: tras votar
    const uint m = gsMin[wave];
    GroupMemoryBarrierWithGroupSync();          // min: tras leer
    return asfloat((m & 0x80000000u) ? (m & 0x7FFFFFFFu) : ~m);
}

bool EmuAnyActive(uint gi, bool active)
{
    if (gi == 0) gsAny = 0;
    GroupMemoryBarrierWithGroupSync();          // any: tras limpiar
    if (active) InterlockedOr(gsAny, 1);
    GroupMemoryBarrierWithGroupSync();          // any: tras votar
    const bool any = gsAny != 0;
    GroupMemoryBarrierWithGroupSync();          // any: tras leer
    return any;
}

[numthreads(GROUP_SIZE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint  idx   = groupId.x * GROUP_SIZE + gi;
    const uint  wave  = WaveOf(gi);
    const uint  lane  = LaneOf(gi);
    const float x     = MakeFloat(idx);
    const uint  trips = Trips(idx);
    const bool  taken = TakesBranch(idx / LOGICAL_WAVE / 2, lane, trips);

    const float thenSum = EmuPrefixSum(gi, lane, taken ? x : 0.0);
    const float elseSum = EmuPrefixSum(gi, lane, taken ? 0.0 : x);
    const float thenMin = EmuActiveMin(wave, lane, x, taken);
    const float elseMin = EmuActiveMin(wave, lane, x, !taken);

    precise float acc = taken ? thenSum : elseSum;
    const float mn    = taken ? thenMin : elseMin;
    bool active       = taken && trips > 0;

    // 8 vueltas como mucho (trips <= 7). El tope evita un TDR si falla la votación.
    for (uint i = 0; i < 64; ++i)
    {
        if (!EmuAnyActive(gi, active)) break;   // igual para todos los hilos del grupo
#if defined(NESTED)
        const uint laps = (asuint(acc) + lane) & 3;
        bool inner      = active && laps > 0;
        for (uint j = 0; j < 8; ++j)            // 4 vueltas como mucho (laps <= 3)
        {
            if (!EmuAnyActive(gi, inner)) break;
            const float part = EmuPrefixSum(gi, lane, inner ? x : 0.0);
            if (inner)
            {
                acc += part;
                inner = (asuint(acc) & 7) != j + 1 && j + 1 < laps;
            }
        }
        const float sum = EmuActiveMin(wave, lane, x, active);
#else
        const float sum = EmuPrefixSum(gi, lane, active ? x : 0.0);
#endif
        if (active)
        {
            acc += sum;
            active = !(acc < mn || (asuint(acc) & 7) == i + 1) && i + 1 < trips;
        }
    }
    gOutput[idx] = uint4(asuint(acc), asuint(mn), lane, 0xC0DEu);
}

#endif
