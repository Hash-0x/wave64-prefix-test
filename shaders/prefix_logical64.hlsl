// prefix_logical64.hlsl
//
// Ruta 2 (principal): suma prefija exclusiva sobre 64 hilos LÓGICOS.
//
// - La posición lógica de cada hilo es SV_GroupIndex (0..63), no la lane física.
// - No se usa ninguna intrinsic de onda: el resultado no depende de cuántas
//   lanes tenga la onda física (32, 64 u otro) ni de cómo reparta el driver
//   los hilos del grupo entre ondas.
// - La comunicación entre hilos pasa por memoria groupshared.
// - Todas las barreras están en flujo de control uniforme para el grupo:
//   el bucle tiene un número fijo de iteraciones y ninguna barrera está
//   dentro de un if que dependa del hilo.
//
// Algoritmo: escaneo inclusivo de Hillis-Steele en log2(64) = 6 pasos,
// y después exclusiva = inclusiva - valor propio.
//
// Salida por hilo (uint4):
//   x = suma exclusiva lógica
//   y = lane lógica (SV_GroupIndex módulo 64)
//   z = 64 (ancho lógico)
//   w = 0xC0DE (marcador de "hilo escrito")

StructuredBuffer<uint>    gInput  : register(t0);
RWStructuredBuffer<uint4> gOutput : register(u0);

#include "common.hlsli"

#define LOGICAL_MARKER 0xC0DEu

// NO_BARRIERS: resultado incorrecto a propósito. Línea base de --bench y control negativo.
#if defined(NO_BARRIERS)
#define SYNC()
#else
#define SYNC() GroupMemoryBarrierWithGroupSync()
#endif

groupshared uint gsScan[GROUP_SIZE];

[numthreads(GROUP_SIZE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint gi : SV_GroupIndex)
{
    const uint idx  = groupId.x * GROUP_SIZE + gi;
    const uint lane = LaneOf(gi);
    const uint v    = gInput[idx];

    gsScan[gi] = v;
    SYNC();          // todos los valores iniciales escritos

    [unroll]
    for (uint offset = 1; offset < LOGICAL_WAVE; offset <<= 1)
    {
        // Lectura siempre dentro de rango: si lane < offset se lee gsScan[0]
        // y el valor se descarta.
        const uint self  = gsScan[gi];
        const uint other = gsScan[(lane >= offset) ? (gi - offset) : 0];
        const uint sum   = (lane >= offset) ? (self + other) : self;

        SYNC();      // todos han leído este paso
        gsScan[gi] = sum;
        SYNC();      // todos han escrito este paso
    }

    const uint exclusive = gsScan[gi] - v;
    gOutput[idx] = uint4(exclusive, lane, LOGICAL_WAVE, LOGICAL_MARKER);
}
