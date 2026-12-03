# RDNA 2 → DXIL: primera prueba

Prototipo para un fragmento sintético gfx1030 wave64, con los 64 hilos activos.
Lee **bytes de instrucciones RDNA 2 reales**, genera HLSL y lo compila con DXC.
No ejecuta el binario AMD directamente. No abre ELF, shaders de juegos ni
binarios completos. No traduce memoria, registros especiales, máscaras ni saltos.

El fragmento recibe en `v0` un dato distinto por hilo. `v_readlane_b32` copia el
dato del hilo 40 a un registro escalar y `v_add_nc_u32_e32` se lo suma al valor
de cada hilo; la prueba lee `v1`. El HLSL representa una wave64 con un grupo de
64 hilos. Usa memoria compartida y una barrera incondicional para leer el hilo
40, sin depender de que el adaptador tenga waves físicas de 64 hilos.

## Prueba en Windows sin GPU

Necesita los requisitos habituales de `build.bat` y Python 3 para esta opción.
Desde la raíz del repo:

```bat
build.bat --rdna2-probe
build\bin\wave64_prefix_test.exe --rdna2-probe
```

El ejecutable selecciona directamente WARP (CPU) y falla si no está disponible.
No hay ruta de respaldo a hardware. Compara 256 salidas contra una referencia CPU
independiente del decodificador y devuelve un código distinto de cero si difieren.
La compilación normal no necesita Python ni incluye el shader experimental.

## Reproducir el binario o probar solo el decodificador

`readlane40.bin` se ensambló con LLVM 19 y contiene solo la sección `.text`.
Con LLVM en el PATH, desde la raíz:

```sh
llvm-mc -triple amdgcn-amd-amdhsa -mcpu=gfx1030 -mattr=+wavefrontsize64 -filetype=obj tools/rdna2/readlane40.s -o rdna2.o
llvm-objcopy --only-section=.text -O binary rdna2.o rdna2.bin
python tools/rdna2/translate.py rdna2.bin probe.hlsl
python tools/rdna2/test_translate.py
```

El decodificador solo acepta su subconjunto acotado y rechaza instrucciones u
operandos no soportados, lecturas de registros sin inicializar y truncamientos.
Un PASS en WARP no prueba equivalencia con hardware RDNA 2 ni rendimiento en NVIDIA.

Referencias: [ISA de AMD RDNA 2](https://www.amd.com/content/dam/amd/en/documents/radeon-tech-docs/instruction-set-architectures/rdna2-shader-instruction-set-architecture.pdf) y [sintaxis gfx1030 de LLVM](https://rocmdocs.amd.com/projects/llvm-project/en/latest/LLVM/llvm/html/AMDGPU/AMDGPUAsmGFX1030.html).
