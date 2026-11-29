// common.hlsli: datos y máscaras compartidos por los shaders y main.cpp.

#define LOGICAL_WAVE 64

// Con GROUP_SIZE=256 hay 4 ondas lógicas por grupo. Las barreras de HLSL abarcan
// el grupo entero, así que cada operación de una onda espera a las otras tres.
#ifndef GROUP_SIZE
#define GROUP_SIZE LOGICAL_WAVE
#endif
#define NUM_WAVES (GROUP_SIZE / LOGICAL_WAVE)

// El driver de NVIDIA no simplifica gi / 64 y gi % 64 en grupos de 64: cuestan un
// 22 % en divergence.hlsl.
#if NUM_WAVES == 1
uint WaveOf(uint gi) { return 0; }
uint LaneOf(uint gi) { return gi; }
#else
uint WaveOf(uint gi) { return gi / LOGICAL_WAVE; }
uint LaneOf(uint gi) { return gi % LOGICAL_WAVE; }
#endif

// Debe coincidir con TakesBranch en main.cpp.
bool TakesBranch(uint group, uint gi, uint v)
{
    switch (group % 8)
    {
        case 0:  return true;
        case 1:  return false;
        case 2:  return gi < 32;
        case 3:  return gi >= 32;
        case 4:  return (gi & 1) != 0;
        case 5:  return gi == 0;
        case 6:  return gi == 63;
        default: return (v & 1) != 0;
    }
}

// Hash y MakeFloat deben coincidir con main.cpp.
uint Hash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

float MakeFloat(uint idx)
{
    const uint h = Hash(idx);
    // Grupos pares: múltiplos de 1/1024 en [-32, 32). Toda suma parcial es exacta.
    if ((idx / LOGICAL_WAVE) % 2 == 0) return float(int(h & 0xFFFF) - 32768) / 1024.0;
    // Grupos impares: signo, exponente 2^-10..2^9 y mantisa al azar. Hay redondeo.
    return asfloat((h & 0x80000000u) | ((117 + ((h >> 23) & 0xFF) % 20) << 23) | (h & 0x7FFFFFu));
}
