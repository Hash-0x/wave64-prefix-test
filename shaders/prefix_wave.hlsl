// prefix_wave.hlsl
//
// Ruta 1 (diagnóstico): suma prefija exclusiva con WavePrefixSum sobre la onda
// FÍSICA que elija el driver. En una GPU con ondas de 32 lanes, la suma se
// reinicia cada 32 hilos; en una onda de 64 abarca los 64.
//
// Compilado con -D NATIVE_WAVE64=1 y perfil cs_6_6, pide una onda de 64 lanes
// con [WaveSize(64)]. Esa variante solo se ejecuta si el adaptador declara
// 64 dentro de [WaveLaneCountMin, WaveLaneCountMax].
//
// Salida por hilo (uint4):
//   x = WavePrefixSum(valor)          suma exclusiva en orden de lanes físicas
//   y = WaveGetLaneIndex()            lane física
//   z = WaveGetLaneCount()            ancho de la onda física
//   w = WaveReadLaneFirst(SV_GroupIndex)  identificador de la onda física
//       (SV_GroupIndex de su primera lane activa), para que la CPU pueda
//       reconstruir qué hilos compartieron onda sin suponer ningún orden.

StructuredBuffer<uint>    gInput  : register(t0);
RWStructuredBuffer<uint4> gOutput : register(u0);

#define LOGICAL_WAVE 64

#if defined(NATIVE_WAVE64)
[WaveSize(64)]
#endif
[numthreads(LOGICAL_WAVE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint idx = groupId.x * LOGICAL_WAVE + gi;
    const uint v   = gInput[idx];

    const uint prefix    = WavePrefixSum(v);
    const uint lane      = WaveGetLaneIndex();
    const uint laneCount = WaveGetLaneCount();
    const uint waveId    = WaveReadLaneFirst(gi);

    gOutput[idx] = uint4(prefix, lane, laneCount, waveId);
}
