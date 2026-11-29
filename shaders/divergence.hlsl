// divergence.hlsl
//
// Operaciones de onda DENTRO de flujo divergente. El programa original, que
// supone una onda de 64 lanes, es:
//
//   if (TakesBranch(...)) {
//       acc = WavePrefixSum(v);                  // solo las lanes de esta rama
//       for (uint i = 0; i < v; ++i) {           // iteraciones distintas por lane
//           acc += WavePrefixCountBits(true) + WaveActiveCountBits(true);
//           if ((acc & 15) == i) break;          // salida que depende de la onda
//       }
//   } else {
//       acc = 1000 + WavePrefixSum(v);           // solo las lanes de la otra rama
//   }
//
// Con NESTED, el cuerpo del bucle es otro bucle divergente (ver la versión
// PHYSICAL): sus vueltas dependen de un resultado de onda, tiene su propio break y
// al salir las lanes del bucle externo vuelven a contarse juntas.
//
// Con DEEP hay tres niveles de bucle y un return en el más interno: la lane deja de
// contar en todas las operaciones de onda posteriores, también tras el if/else.
// En la versión PHYSICAL, WARP no vuelve a juntar las lanes tras esos bucles y la
// RTX 4070 SUPER sí; la referencia y la traducción suponen que se juntan.
//
// - Sin PHYSICAL: traducción a 64 hilos lógicos. Las ramas se convierten en
//   predicados para que todos los hilos alcancen todas las barreras, y el bucle
//   sigue hasta que una votación emulada dice que no queda ninguna lane activa.
// - Con PHYSICAL: el programa original sobre la onda física del driver. Sirve
//   para validar la referencia de CPU contra hardware real.

StructuredBuffer<uint>    gInput  : register(t0);
RWStructuredBuffer<uint4> gOutput : register(u0);

#include "common.hlsli"

#define LOGICAL_MARKER 0xC0DEu

#if defined(PHYSICAL)

[numthreads(LOGICAL_WAVE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint idx    = groupId.x * LOGICAL_WAVE + gi;
    const uint v      = gInput[idx];
    const uint waveId = WaveReadLaneFirst(gi);

    uint acc;
    if (TakesBranch(groupId.x, gi, v))
    {
        acc = WavePrefixSum(v);
        for (uint i = 0; i < v; ++i)
        {
#if defined(DEEP)
            const uint t2 = (acc + gi) & 3;
            for (uint j = 0; j < t2; ++j)
            {
                const uint t3 = 1 + (acc & 1);
                for (uint k = 0; k < t3; ++k)
                {
                    acc += WavePrefixCountBits(true) + WaveActiveCountBits(true);
                    if ((acc & 31) == 5)
                    {
                        gOutput[idx] = uint4(acc + 5000, WaveGetLaneIndex(), WaveGetLaneCount(), waveId);
                        return;
                    }
                    if ((acc & 7) == k) break;
                }
                acc += WaveActiveCountBits(true);   // las que siguen en el bucle medio
            }
#elif defined(NESTED)
            const uint trips = (acc + gi) & 3;
            for (uint j = 0; j < trips; ++j)
            {
                acc += WavePrefixCountBits(true) + WaveActiveCountBits(true);
                if ((acc & 7) == j) break;
            }
            acc += WaveActiveCountBits(true);   // otra vez todas las del bucle externo
#else
            acc += WavePrefixCountBits(true) + WaveActiveCountBits(true);
#endif
            if ((acc & 15) == i) break;
        }
    }
    else
    {
        acc = 1000 + WavePrefixSum(v);
    }
#if defined(DEEP)
    acc += 10000 * WaveActiveCountBits(true);       // todas menos las que volvieron
#endif
    gOutput[idx] = uint4(acc, WaveGetLaneIndex(), WaveGetLaneCount(), waveId);
}

#else

groupshared uint gsScan[GROUP_SIZE];
groupshared uint gsBallot[NUM_WAVES][2];

// WavePrefixSum de 64 lanes. Las lanes inactivas aportan x = 0.
uint EmuPrefixSum(uint gi, uint lane, uint x)
{
    gsScan[gi] = x;
    GroupMemoryBarrierWithGroupSync();          // scan: inicial

    [unroll]
    for (uint offset = 1; offset < LOGICAL_WAVE; offset <<= 1)
    {
        const uint self  = gsScan[gi];
        const uint other = gsScan[(lane >= offset) ? (gi - offset) : gi];
        const uint sum   = (lane >= offset) ? (self + other) : self;

        GroupMemoryBarrierWithGroupSync();      // scan: tras leer
        gsScan[gi] = sum;
        GroupMemoryBarrierWithGroupSync();      // scan: tras escribir
    }
    return gsScan[gi] - x;
}

// WaveActiveBallot de 64 lanes. groupActive indica si queda alguna lane activa en
// CUALQUIER onda del grupo: es lo único que puede decidir la salida del bucle.
uint2 EmuBallot(uint wave, uint lane, bool active, out bool groupActive)
{
    if (lane < 2) gsBallot[wave][lane] = 0;
    GroupMemoryBarrierWithGroupSync();          // ballot: tras limpiar
    if (active) InterlockedOr(gsBallot[wave][lane >> 5], 1u << (lane & 31));
    GroupMemoryBarrierWithGroupSync();          // ballot: tras votar
    const uint2 b = uint2(gsBallot[wave][0], gsBallot[wave][1]);
    uint any = 0;
    [unroll]
    for (uint w = 0; w < NUM_WAVES; ++w) any |= gsBallot[w][0] | gsBallot[w][1];
    groupActive = any != 0;
    GroupMemoryBarrierWithGroupSync();          // ballot: tras leer (se reutiliza en el bucle)
    return b;
}

// WavePrefixCountBits(true) + WaveActiveCountBits(true) a partir del ballot.
uint EmuCounts(uint2 b, uint lane)
{
    const uint below  = (1u << (lane & 31)) - 1;
    const uint prefix = (lane < 32) ? countbits(b.x & below)
                                    : countbits(b.x) + countbits(b.y & below);
    return prefix + countbits(b.x) + countbits(b.y);
}

[numthreads(GROUP_SIZE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint idx  = groupId.x * GROUP_SIZE + gi;
    const uint wave = WaveOf(gi);
    const uint lane = LaneOf(gi);
    const uint v    = gInput[idx];

    const bool taken      = TakesBranch(idx / LOGICAL_WAVE, lane, v);
    const uint thenPrefix = EmuPrefixSum(gi, lane, taken ? v : 0);
    const uint elsePrefix = EmuPrefixSum(gi, lane, taken ? 0 : v);

    uint acc    = taken ? thenPrefix : 1000 + elsePrefix;
    bool active = taken && v > 0;
#if defined(DEEP)
    bool alive  = true;                         // aún no ha hecho return
#endif

    // Termina por votación, en 16 vueltas como mucho (v <= 15). El tope evita que
    // un error de sincronización cuelgue la GPU (TDR) en vez de dar FAIL.
    for (uint i = 0; i < 64; ++i)
    {
        bool groupActive;
        const uint2 b = EmuBallot(wave, lane, active, groupActive);
        if (!groupActive) break;                // igual para todos los hilos del grupo
#if defined(DEEP)
        const uint t2 = (acc + lane) & 3;
        bool mid      = active && t2 > 0;
        for (uint j = 0; j < 8; ++j)            // 4 vueltas como mucho (t2 <= 3)
        {
            bool groupMid;
            const uint2 bm = EmuBallot(wave, lane, mid, groupMid);
            if (!groupMid) break;
            const uint t3 = 1 + (acc & 1);
            bool inner    = mid;
            for (uint k = 0; k < 8; ++k)        // 3 vueltas como mucho (t3 <= 2)
            {
                bool groupInner;
                const uint2 bi = EmuBallot(wave, lane, inner, groupInner);
                if (!groupInner) break;
                if (inner)
                {
                    acc += EmuCounts(bi, lane);
                    inner = (acc & 7) != k && k + 1 < t3;
                    if ((acc & 31) == 5)
                    {
                        acc += 5000;
                        alive = false; active = false; mid = false; inner = false;
                    }
                }
            }
            // Hay que volver a votar: las que hicieron return ya no cuentan.
            bool groupAfter;
            const uint2 after = EmuBallot(wave, lane, mid, groupAfter);
            if (mid)
            {
                acc += countbits(after.x) + countbits(after.y);
                mid = j + 1 < t2;
            }
        }
        if (active) active = (acc & 15) != i && i + 1 < v;
#elif defined(NESTED)
        const uint trips = (acc + lane) & 3;
        bool inner       = active && trips > 0;
        for (uint j = 0; j < 64; ++j)           // 4 vueltas como mucho (trips <= 3)
        {
            bool groupInner;
            const uint2 bi = EmuBallot(wave, lane, inner, groupInner);
            if (!groupInner) break;
            if (inner)
            {
                acc += EmuCounts(bi, lane);
                inner = (acc & 7) != j && j + 1 < trips;
            }
        }
        // El bucle interno no cambia qué lanes siguen en el externo: b aún vale.
        if (active)
        {
            acc += countbits(b.x) + countbits(b.y);
            active = (acc & 15) != i && i + 1 < v;
        }
#else
        if (active)
        {
            acc += EmuCounts(b, lane);
            active = (acc & 15) != i && i + 1 < v;
        }
#endif
    }
#if defined(DEEP)
    bool groupAlive;
    const uint2 last = EmuBallot(wave, lane, alive, groupAlive);
    if (alive) acc += 10000 * (countbits(last.x) + countbits(last.y));
#endif
    gOutput[idx] = uint4(acc, lane, LOGICAL_WAVE, LOGICAL_MARKER);
}

#endif
