// specials.hlsl
//
// WavePrefixSum, WaveActiveMin y WaveActiveMax de 64 lanes con NaN, infinitos,
// ceros con signo y denormales. Se compila de cuatro formas:
//
//   cs_6_2 -denorm preserve                   float, denormales conservados
//   cs_6_2 -denorm ftz -D FTZ=1               float, denormales a cero
//   cs_6_2 -enable-16bit-types -D HALF=1      float16_t nativo
//   cs_6_0 -D HALF=1 -D MINPREC=1             min16float (precisión a elección del driver)
//
// HLSL no dice si WaveActiveMin/Max cuentan los NaN. La traducción los ignora, como
// min() y max(), y solo devuelve NaN si todas las lanes lo son.
//
// Con DIVERGENT, las operaciones van dentro de un if/else y un bucle:
//
//   if (TakesBranch(...)) {
//       acc = WavePrefixSum(x);  lo = WaveActiveMin(x);  hi = WaveActiveMax(x);
//       for (uint i = 0; i < trips; ++i) {
//           acc += WavePrefixSum(x);
//           if (acc < WaveActiveMin(x) || acc > hi) break;   // con un NaN, no sale
//       }
//   } else {
//       acc = WavePrefixSum(x);  lo = WaveActiveMin(x);  hi = WaveActiveMax(x);
//   }
//
// Con NESTED además, el cuerpo del bucle es otro bucle divergente que suma hasta
// (lane + i) & 3 veces o hasta que acc < WaveActiveMin(x); después se compara como
// antes. El mínimo hace visible si una lane con NaN sale antes de tiempo.
//
// Salida sin PHYSICAL: x = suma exclusiva, y = mínimo, z = máximo (bits),
//                      w = lane lógica | 0xC0DE0000. Con MINPREC, x es un float de 32 bits.
// Con PHYSICAL:        w = lane | ancho << 8 | id de onda << 16.

#include "common.hlsli"

RWStructuredBuffer<uint4> gOutput : register(u0);

#if defined(MINPREC)
typedef min16float real;
real FromBits(uint b) { return (min16float)f16tof32(b); }
uint SumBits(real r)  { return asuint((float)r); }
#elif defined(HALF)
typedef float16_t real;
real FromBits(uint b) { return asfloat16((uint16_t)b); }
uint SumBits(real r)  { return asuint16(r); }
#else
typedef float real;
real FromBits(uint b) { return asfloat(b); }
uint SumBits(real r)  { return asuint(r); }
#endif

#if defined(HALF)
#define SIGN_BIT  0x8000u
#define INF_BITS  0x7C00u
#define ALL_BITS  0xFFFFu
#else
#define SIGN_BIT  0x80000000u
#define INF_BITS  0x7F800000u
#define ALL_BITS  0xFFFFFFFFu
#endif

// Debe coincidir con MakeSpecial en main.cpp.
uint MakeSpecial(uint idx)
{
    const uint h     = Hash(idx);
    const uint group = idx / LOGICAL_WAVE;
    const uint lane  = idx % LOGICAL_WAVE;
    const uint p     = Hash(group ^ 0x5bd1e995u) & 63;
    const uint q     = (p + 17) & 63;
#if defined(HALF)
    const uint sign   = (h >> 16) & SIGN_BIT;
    const uint normal = sign | ((10 + ((h >> 10) & 7)) << 10) | (h & 0x3FF);
    const uint small  = sign | (h & 0x3FF);
    const uint edge   = sign | (h & 0x7FF);
    const uint nan    = sign | INF_BITS | 1 | (h & 0x3FF);
#else
    const uint sign   = h & SIGN_BIT;
    const uint normal = asuint(float(int(h & 0xFFFF) - 32768) / 1024.0);
    const uint small  = sign | (h & 0x1FFFF);
    const uint edge   = sign | (h & 0xFFFFFF);
    const uint nan    = sign | INF_BITS | 1 | (h & 0x7FFFFF);
#endif
    switch (group % 8)
    {
        case 0:  return small;                                      // solo denormales
        case 1:  return edge;                                       // denormales y normales mínimos
        case 2:  return lane == p ? INF_BITS : normal;              // +inf
        case 3:  return lane == p ? INF_BITS : lane == q ? (INF_BITS | SIGN_BIT) : normal;  // +inf y -inf
        case 4:  return lane == p ? nan : normal;                   // un NaN
        case 5:  return sign;                                       // +0 y -0
        case 6:  return lane == p ? nan : lane == q ? INF_BITS : normal;  // NaN e inf
        default: return nan;                                        // todo NaN
    }
}

#if defined(PHYSICAL)

[numthreads(LOGICAL_WAVE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint idx    = groupId.x * LOGICAL_WAVE + gi;
    const real x      = FromBits(MakeSpecial(idx));
    const uint waveId = WaveReadLaneFirst(gi);
#if defined(DIVERGENT)
    const uint trips = Hash(idx + 0x9E3779B9u) & 7;
    precise real sum;
    precise real lo;
    precise real hi;
    if (TakesBranch(idx / LOGICAL_WAVE / 8, gi, trips))
    {
        sum = WavePrefixSum(x);
        lo  = WaveActiveMin(x);
        hi  = WaveActiveMax(x);
        for (uint i = 0; i < trips; ++i)
        {
#if defined(NESTED)
            const uint laps = (gi + i) & 3;
            for (uint j = 0; j < laps; ++j)
            {
                sum += WavePrefixSum(x);
                if (sum < WaveActiveMin(x)) break;
            }
#else
            sum += WavePrefixSum(x);
#endif
            if (sum < WaveActiveMin(x) || sum > hi) break;
        }
    }
    else
    {
        sum = WavePrefixSum(x);
        lo  = WaveActiveMin(x);
        hi  = WaveActiveMax(x);
    }
#else
    precise const real sum = WavePrefixSum(x);
    precise const real lo  = WaveActiveMin(x);
    precise const real hi  = WaveActiveMax(x);
#endif
    gOutput[idx] = uint4(SumBits(sum), SumBits(lo), SumBits(hi),
                         WaveGetLaneIndex() | (WaveGetLaneCount() << 8) | (waveId << 16));
}

#elif defined(DIVERGENT)

groupshared uint gsVal[GROUP_SIZE];
groupshared real gsScan[GROUP_SIZE];
groupshared uint gsMin[NUM_WAVES];
groupshared uint gsMax[NUM_WAVES];
groupshared uint gsAny;  // de todo el grupo: solo así la salida del bucle es uniforme

// Las lanes inactivas aportan +0 (bits = 0).
real EmuPrefixSum(uint gi, uint lane, uint bits)
{
    gsVal[gi] = bits;
    GroupMemoryBarrierWithGroupSync();          // scan: inicial
    gsScan[gi] = (lane > 0) ? FromBits(gsVal[gi - 1]) : (real)0.0;
    GroupMemoryBarrierWithGroupSync();          // scan: semilla

    [unroll]
    for (uint offset = 1; offset < LOGICAL_WAVE; offset <<= 1)
    {
        const bool add = lane >= offset;
        const uint src = add ? (gi - offset) : 0;
        precise const real sum = add ? (real)(gsScan[gi] + gsScan[src]) : gsScan[gi];

        GroupMemoryBarrierWithGroupSync();      // scan: tras leer
        gsScan[gi] = sum;
        GroupMemoryBarrierWithGroupSync();      // scan: tras escribir
    }
    return gsScan[gi];
}

// x = mínimo, y = máximo (bits) de las lanes activas que no son NaN.
uint2 EmuMinMax(uint wave, uint lane, uint bits, bool active)
{
    uint vote = bits;
#if defined(FTZ)
    if ((bits & INF_BITS) == 0) vote = bits & SIGN_BIT;
#endif
    const uint key = (vote & SIGN_BIT) ? (~vote & ALL_BITS) : (vote | SIGN_BIT);

    if (lane == 0) { gsMin[wave] = ALL_BITS; gsMax[wave] = 0; }
    GroupMemoryBarrierWithGroupSync();          // min: tras limpiar
    if (active && (bits & ~SIGN_BIT) <= INF_BITS)
    {
        InterlockedMin(gsMin[wave], key);
        InterlockedMax(gsMax[wave], key);
    }
    GroupMemoryBarrierWithGroupSync();          // min: tras votar
    const uint kmin = gsMin[wave];
    const uint kmax = gsMax[wave];
    GroupMemoryBarrierWithGroupSync();          // min: tras leer
    return uint2((kmin & SIGN_BIT) ? (kmin & ~SIGN_BIT) : (~kmin & ALL_BITS),
                 (kmax & SIGN_BIT) ? (kmax & ~SIGN_BIT) : (~kmax & ALL_BITS));
}

bool EmuAnyActive(uint gi, bool active)
{
    if (gi == 0) gsAny = 0;
    GroupMemoryBarrierWithGroupSync();          // any: tras limpiar
    if (active) InterlockedOr(gsAny, 1);
    GroupMemoryBarrierWithGroupSync();          // any: tras votar
#if defined(NESTED)
    const bool any = gsAny != 0;
    GroupMemoryBarrierWithGroupSync();          // any: tras leer
    return any;
#else
    return gsAny != 0;                          // sin tercera barrera: EmuPrefixSum las trae
#endif
}

[numthreads(GROUP_SIZE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint idx   = groupId.x * GROUP_SIZE + gi;
    const uint wave  = WaveOf(gi);
    const uint lane  = LaneOf(gi);
    const uint bits  = MakeSpecial(idx);
    const uint trips = Hash(idx + 0x9E3779B9u) & 7;
    const bool taken = TakesBranch(idx / LOGICAL_WAVE / 8, lane, trips);

    const real  thenSum = EmuPrefixSum(gi, lane, taken ? bits : 0);
    const real  elseSum = EmuPrefixSum(gi, lane, taken ? 0 : bits);
    const uint2 thenMM  = EmuMinMax(wave, lane, bits, taken);
    const uint2 elseMM  = EmuMinMax(wave, lane, bits, !taken);

    precise real acc = taken ? thenSum : elseSum;
    const uint2  mm  = taken ? thenMM : elseMM;
    const real   hi  = FromBits(mm.y);
    bool active      = taken && trips > 0;

    // 8 vueltas como mucho (trips <= 7). El tope evita un TDR si falla la votación.
    for (uint i = 0; i < 64; ++i)
    {
        if (!EmuAnyActive(gi, active)) break;   // igual para todos los hilos del grupo
#if defined(NESTED)
        const uint laps = (lane + i) & 3;
        bool inner      = active && laps > 0;
        for (uint j = 0; j < 8; ++j)            // 4 vueltas como mucho (laps <= 3)
        {
            if (!EmuAnyActive(gi, inner)) break;
            const real part = EmuPrefixSum(gi, lane, inner ? bits : 0);
            const real lim  = FromBits(EmuMinMax(wave, lane, bits, inner).x);
            if (inner)
            {
                acc += part;
                inner = !(acc < lim) && j + 1 < laps;
            }
        }
#else
        const real sum = EmuPrefixSum(gi, lane, active ? bits : 0);
#endif
        const real lo  = FromBits(EmuMinMax(wave, lane, bits, active).x);
        if (active)
        {
#if !defined(NESTED)
            acc += sum;
#endif
            // No es lo mismo que acc >= lo && acc <= hi: con un NaN hay que seguir.
            active = !(acc < lo || acc > hi) && i + 1 < trips;
        }
    }
    gOutput[idx] = uint4(SumBits(acc), mm.x, mm.y, lane | 0xC0DE0000u);
}

#else

groupshared uint gsVal[GROUP_SIZE];
groupshared real gsScan[GROUP_SIZE];
groupshared uint gsMin[NUM_WAVES];
groupshared uint gsMax[NUM_WAVES];

[numthreads(GROUP_SIZE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint idx  = groupId.x * GROUP_SIZE + gi;
    const uint wave = WaveOf(gi);
    const uint lane = LaneOf(gi);
    const uint bits = MakeSpecial(idx);

    uint vote = bits;
#if defined(FTZ)
    // Medido en la RTX 4070 SUPER y en WARP: WaveActiveMin/Max también los ponen a cero.
    if ((bits & INF_BITS) == 0) vote = bits & SIGN_BIT;
#endif
    // Entero sin signo con el mismo orden que el float.
    const uint key = (vote & SIGN_BIT) ? (~vote & ALL_BITS) : (vote | SIGN_BIT);

    gsVal[gi] = bits;
    if (lane == 0) { gsMin[wave] = ALL_BITS; gsMax[wave] = 0; }
    GroupMemoryBarrierWithGroupSync();          // inicial

    // Comparación entera: isnan() podría optimizarse suponiendo que no hay NaN.
    if ((bits & ~SIGN_BIT) <= INF_BITS)
    {
        InterlockedMin(gsMin[wave], key);
        InterlockedMax(gsMax[wave], key);
    }
    gsScan[gi] = (lane > 0) ? FromBits(gsVal[gi - 1]) : (real)0.0;
    GroupMemoryBarrierWithGroupSync();          // semilla

    [unroll]
    for (uint offset = 1; offset < LOGICAL_WAVE; offset <<= 1)
    {
        const bool add = lane >= offset;
        const uint src = add ? (gi - offset) : 0;
        precise const real sum = add ? (real)(gsScan[gi] + gsScan[src]) : gsScan[gi];

        GroupMemoryBarrierWithGroupSync();      // tras leer
        gsScan[gi] = sum;
        GroupMemoryBarrierWithGroupSync();      // tras escribir
    }

    const uint kmin = gsMin[wave];
    const uint kmax = gsMax[wave];
    const uint lo = (kmin & SIGN_BIT) ? (kmin & ~SIGN_BIT) : (~kmin & ALL_BITS);
    const uint hi = (kmax & SIGN_BIT) ? (kmax & ~SIGN_BIT) : (~kmax & ALL_BITS);
    gOutput[idx] = uint4(SumBits(gsScan[gi]), lo, hi, lane | 0xC0DE0000u);
}

#endif
