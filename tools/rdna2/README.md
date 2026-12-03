# RDNA 2 → DXIL: tres pruebas

Prototipo para fragmentos sintéticos gfx1030 wave64, con todos los hilos inicialmente activos.
Lee **bytes de instrucciones RDNA 2 reales**, genera HLSL y lo compila con DXC.
No ejecuta el binario AMD directamente. No abre ELF, shaders de juegos ni
binarios completos. No traduce saltos generales ni memoria global. Admite el patrón
de máscaras de ejecución (EXEC) y el intercambio LDS descritos abajo.

El caso original, `readlane40`, recibe en `v0` un dato distinto por hilo. `v_readlane_b32` copia el
dato del hilo 40 a un registro escalar y `v_add_nc_u32_e32` se lo suma al valor
de cada hilo; la prueba lee `v1`. El HLSL representa una wave64 con un grupo de
64 hilos. Usa memoria compartida y una barrera incondicional para leer el hilo
40, sin depender de que el adaptador tenga waves físicas de 64 hilos.

El segundo caso, `split_wave64`, recibe además el índice de lane en `v2`.
Lee las lanes 40 y 8 antes de divergir. La comparación y las instrucciones
escalares del binario guardan EXEC, activan las lanes 0–31, activan la mitad
complementaria y restauran EXEC. El traductor convierte ese patrón en un
`if/else`: las lanes 0–31 suman el valor de la 40; las 32–63, el de la 8.
Ninguna barrera va dentro de la rama. Se rechazan patrones no reconocidos,
máscaras anidadas y lecturas entre lanes con EXEC parcial.

El tercer caso, `lds_swap_wave64`, usa dos waves de 64 hilos por grupo.
Cada hilo calcula su dirección en bytes y escribe en LDS con `ds_write_b32`.
El traductor exige `s_waitcnt lgkmcnt(0)` y `s_barrier` antes de la lectura.
Después, cada hilo usa XOR 64 sobre su **índice dentro del grupo** para leer
el dato de la otra wave con `ds_read_b32`, y el binario espera de nuevo antes
de consumir el resultado. HLSL usa un único arreglo `groupshared` de 128
elementos y una barrera de grupo incondicional. Las esperas RDNA se validan
como parte del patrón; en HLSL, la barrera y la dependencia de datos preservan
el orden. El perfil actual admite direcciones alineadas deducidas de esos
índices, sin offsets adicionales, atomics ni máscaras parciales.

## Prueba en Windows sin GPU

Necesita los requisitos habituales de `build.bat` y Python 3 para esta opción.
Desde la raíz del repo:

```bat
build.bat --rdna2-probe
build\bin\wave64_prefix_test.exe --rdna2-probe
```

El ejecutable selecciona directamente WARP (CPU) y falla si no está disponible.
No hay ruta de respaldo a hardware. Compara 256 salidas de cada prueba de wave y 512 del caso LDS (cuatro
grupos de 128) contra una referencia CPU independiente del decodificador. Devuelve
un código distinto de cero si difieren.
La compilación normal no necesita Python ni incluye los shaders experimentales.

## Reproducir el binario o probar solo el decodificador

Los archivos `.bin` se ensamblaron con LLVM 19 y contienen solo la sección `.text`.
Para regenerar los otros casos, sustituye el archivo `.s` de entrada. Para LDS
usa `lds_swap_wave64.s` y añade `--group-size 128` al traducir: el tamaño del
grupo forma parte de la interfaz del fragmento, no está en los bytes de `.text`.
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
