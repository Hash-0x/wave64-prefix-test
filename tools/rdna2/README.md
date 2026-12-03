# RDNA 2 → DXIL: cuatro pruebas

Prototipo para fragmentos sintéticos gfx1030 wave64, con todos los hilos inicialmente activos.
Lee **bytes de instrucciones RDNA 2 reales**, genera HLSL y lo compila con DXC.
No ejecuta el binario AMD directamente. Admite fragmentos crudos y un perfil
acotado de objetos AMDHSA `.hsaco` enlazados. No admite shaders de juegos,
saltos generales ni reasignación arbitraria de recursos.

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

El cuarto caso, `global_lds_wave64`, añade un `global_load_dword` antes del
intercambio LDS y un `global_store_dword` al final. La ABI fija asocia
`s[0:1]` a la entrada `t0`, `s[2:3]` a la salida `u0` y `s8` al número de
elementos lógicos pasado en `b0`. `v5` es el índice global de hilo; la dirección
es ese índice por cuatro, en bytes. El anfitrión debe proporcionar dos buffers
distintos, ambos con capacidad para al menos ese número de enteros de 32 bits,
y despachar grupos unidimensionales de 128 hilos que cubran la entrada. El perfil
no admite otras asignaciones de recursos, offsets, ni direcciones arbitrarias.

El binario enmascara la carga y la escritura con la comparación de `v5` y `s8`.
Los hilos sobrantes aportan cero a LDS y todos recuperan EXEC antes de la
barrera. El traductor exige esa restauración y valida las esperas de la carga,
la escritura y el intercambio. Así evita tanto la escritura fuera del rango
lógico como una barrera alcanzada solo por una parte del grupo.

## Prueba en Windows sin GPU

Necesita los requisitos habituales de `build.bat` y Python 3 para esta opción.
Desde la raíz del repo:

```bat
build.bat --rdna2-probe
build\bin\wave64_prefix_test.exe --rdna2-probe
```

El ejecutable selecciona directamente WARP (CPU) y falla si no está disponible.
No hay ruta de respaldo a hardware. Compara 256 salidas de cada prueba de wave y 512 del caso LDS (cuatro
grupos de 128) contra una referencia CPU independiente del decodificador.
El caso global añade una prueba de 256 elementos y otra de 193. Para esta
última, los 63 elementos físicos más allá del final lógico están inicializados
con valores no nulos en la entrada y con un centinela distinto en la salida.
Se verifican los 193 resultados (incluidos los ceros de los pares ausentes) y
los 63 centinelas, que deben conservarse. Cualquier diferencia hace fallar la
prueba.
La compilación normal no necesita Python ni incluye los shaders experimentales.

## Entrada desde un objeto enlazado .hsaco

`global_lds_hsaco.hsaco` es un ELF64 AMDHSA V5 ensamblado y enlazado con
LLVM 19, no una sección `.text` renombrada. El traductor encuentra el kernel
por nombre, coteja el descriptor con el punto de entrada y valida los metadatos:
wave64, grupo 128×1×1, LDS y tres argumentos. Sigue las instrucciones
`s_load_dword[x2]` desde el puntero de argumentos y usa el tipo, acceso y offset
de cada argumento para enlazar los buffers y el contador. También valida el
prólogo que convierte el ID de grupo y el ID local en el índice global.

```bat
python -m pip install -r tools/rdna2/requirements-hsaco.txt
build.bat --rdna2-probe --hsaco
build\bin\wave64_prefix_test.exe --rdna2-hsaco
```

Para regenerar el objeto y generar HLSL sin extraer `.text` manualmente:

```sh
llvm-mc -triple amdgcn-amd-amdhsa -mcpu=gfx1030 -mattr=+wavefrontsize64 -filetype=obj tools/rdna2/global_lds_hsaco.s -o hsaco.o
ld.lld -shared hsaco.o -o probe.hsaco
python tools/rdna2/translate.py --kernel global_lds_hsaco probe.hsaco probe.hlsl
python tools/rdna2/test_hsaco.py
```

Se rechazan objetos con relocaciones, símbolos ausentes, otras arquitecturas
o una ABI incompatible. Este perfil requiere símbolos dinámicos con tamaño
y los metadatos de acceso a recursos; no admite cualquier kernel de ROCm.
La CI ejecuta los tamaños 256 y 193 en WARP también por esta ruta.

## Entrada compilada desde OpenCL C

`pointwise.hsaco` contiene dos kernels **generados por Clang 19.1.7**, no
ensamblador escrito a mano. Ambos leen un entero, eligen su transformación y
guardan el resultado. `pointwise_parity` decide por paridad y
`pointwise_threshold` por umbral; el segundo invierte también el orden de los
buffers en la firma. El traductor sigue los valores de registros, el enmascarado
EXEC y el salto al final, los pares de dirección de 64 bits, las esperas, la
comparación y la selección. Los metadatos determinan qué buffer es de lectura
y cuál de escritura. No depende del nombre del kernel para elegir la operación.

Este perfil admite un solo bloque enmascarado para accesos lineales de 32 bits,
sin LDS, bucles ni saltos generales. El índice es unidimensional; con los
límites de despacho D3D12 el desplazamiento en bytes cabe en 32 bits. Se
rechazan direcciones no demostradas e instrucciones fuera de ese subconjunto.
La prueba en WARP verifica 256 y 193 elementos por kernel con una referencia
CPU; en el grupo parcial comprueba también que no se toquen los 63 centinelas.

```sh
clang --target=amdgcn-amd-amdhsa -mcpu=gfx1030 -mwavefrontsize64 -mcode-object-version=5 -nogpulib -x cl -O2 -c tools/rdna2/pointwise.cl -o pointwise.o
ld.lld -shared pointwise.o -o pointwise.hsaco
python tools/rdna2/translate.py --kernel pointwise_parity pointwise.hsaco pointwise.hlsl
python tools/rdna2/test_pointwise.py
```

Para ejecutar ambos en Windows, tras instalar los requisitos `.hsaco`:

```bat
build.bat --rdna2-probe --hsaco
build\bin\wave64_prefix_test.exe --rdna2-opencl
```

## Bucle uniforme compilado desde OpenCL

`uniform_loop.hsaco` se compila con Clang 19.1.7 desde `uniform_loop.cl`.
Añade un segundo argumento escalar (`rounds`) y aplica
`(valor ^ 21) + 7` a cada elemento entre cero y dieciséis veces. El número
de vueltas es uniforme y se limita en el propio kernel. El traductor valida
el salto de cero vueltas, la espera de la carga, la actualización del
acumulador y el salto hacia atrás que comprueba el contador. Emite un
`for` en HLSL sin desenrollarlo y rechaza saltos que salgan de esa forma,
contadores no acotados, bucles anidados y operaciones de memoria en el cuerpo.

```sh
clang --target=amdgcn-amd-amdhsa -mcpu=gfx1030 -mwavefrontsize64 -mcode-object-version=5 -nogpulib -x cl -O2 -c tools/rdna2/uniform_loop.cl -o uniform_loop.o
ld.lld -shared uniform_loop.o -o uniform_loop.hsaco
python tools/rdna2/translate.py --kernel uniform_loop uniform_loop.hsaco uniform_loop.hlsl
python tools/rdna2/test_uniform_loop.py
```

En Windows, `build.bat --rdna2-probe --hsaco` incluye el shader. Al ejecutar
`build\bin\wave64_prefix_test.exe --rdna2-loop`, WARP verifica 193 salidas
y 63 centinelas por pasada para 0, 1, 4 y 16 vueltas. También se solicita 31
para comprobar que se limita a 16.

## Bucle divergente compilado desde OpenCL

`divergent_loop.hsaco` se compila con Clang 19.1.7 desde
`divergent_loop.cl`. Cada hilo toma el número de vueltas de su propio dato,
con un máximo de 16. El perfil comprueba que las lanes de cero vueltas se
salten el bucle, que las que terminan se acumulen y se retiren de EXEC, y que
ambas se reincorporen antes de la transformación y escritura finales. El
HLSL usa un contador por hilo dentro del control de límites original. No
admite bucles anidados, barreras ni accesos a memoria dentro del cuerpo.

```sh
clang --target=amdgcn-amd-amdhsa -mcpu=gfx1030 -mwavefrontsize64 -mcode-object-version=5 -nogpulib -x cl -O2 -c tools/rdna2/divergent_loop.cl -o divergent_loop.o
ld.lld -shared divergent_loop.o -o divergent_loop.hsaco
python tools/rdna2/translate.py --kernel divergent_loop divergent_loop.hsaco divergent_loop.hlsl
python tools/rdna2/test_divergent_loop.py
```

En Windows, `build.bat --rdna2-probe --hsaco` incluye el shader. Al ejecutar
`build\bin\wave64_prefix_test.exe --rdna2-divergent` se verifican dos
pasadas de 193 elementos: una mezcla solicitudes de 0, 3, 16 y 31 vueltas;
en la otra todos los hilos piden cero. Cada pasada comprueba 63 centinelas
fuera del rango lógico, y todas se ejecutan exclusivamente en WARP.

## Bucle divergente seguido de intercambio LDS

`fused_exchange.hsaco` se compila con Clang 19.1.7 desde
`fused_exchange.cl`. Un primer control de límites protege la lectura
global y el bucle de cada hilo. Después se restaura EXEC **para los 128
hilos**: los que no tienen entrada aportan cero a LDS. La espera y la barrera
van fuera de ambas ramas. Un segundo control de límites protege la lectura
del hilo de la otra wave y la escritura global. Se validan direcciones,
máscaras, esperas, la barrera incondicional y el dato que se escribe.

```sh
clang --target=amdgcn-amd-amdhsa -mcpu=gfx1030 -mwavefrontsize64 -mcode-object-version=5 -nogpulib -x cl -O2 -c tools/rdna2/fused_exchange.cl -o fused_exchange.o
ld.lld -shared fused_exchange.o -o fused_exchange.hsaco
python tools/rdna2/translate.py --kernel fused_exchange fused_exchange.hsaco fused_exchange.hlsl
python tools/rdna2/test_fused_exchange.py
```

En Windows, `build.bat --rdna2-probe --hsaco` incluye el shader.
`build\bin\wave64_prefix_test.exe --rdna2-exchange` compara 256 y 193
resultados con la CPU en WARP, incluidos los ceros de parejas ausentes y
los 63 centinelas del grupo parcial.

## Demo de posprocesado nocturno

La escena original de pixel art se dibuja a 320×180 con un pase de
cómputo D3D12 escrito en HLSL. Un segundo pase aplica el filtro de color
desde `night_grade.hsaco`, compilado con Clang 19.1.7 y traducido a DXIL.
Las dos etapas operan sobre buffers RGBA8 empaquetados; no son texturas
ni un pase integrado en un motor. El banco relee y vuelve a subir el
fotograma entre pases para verificar los píxeles, no para medir rendimiento.
Los dos pases usan exclusivamente WARP.

```bat
python -m pip install -r tools/rdna2/requirements-hsaco.txt
build.bat --rdna2-probe --hsaco
build\bin\wave64_prefix_test.exe --rdna2-night-demo night-demo
python tools/rdna2/export_night_demo.py night-demo
```

La demo compara los 57 600 píxeles del filtro con una referencia CPU y
verifica también un grupo sobrante de 128 posiciones fuera del rango.
Exporta `antes.png`, `despues.png` y una `comparativa.png` vertical; la CI
publica las tres como el artefacto `rdna2-night-demo`.

Para reconstruir y traducir solo el filtro:

```sh
clang --target=amdgcn-amd-amdhsa -mcpu=gfx1030 -mwavefrontsize64 -mcode-object-version=5 -nogpulib -x cl -O2 -c tools/rdna2/night_grade.cl -o night_grade.o
ld.lld -shared night_grade.o -o night_grade.hsaco
python tools/rdna2/translate.py --kernel night_grade night_grade.hsaco night_grade.hlsl
```

## La misma demo con dos texturas 2D

`--texture2d` retargetea los accesos lineales ya validados de un kernel
OpenCL punto a punto a `Texture2D<uint>` y `RWTexture2D<uint>`. El
anfitrión usa `R32_UINT` con un RGBA8 empaquetado por texel, coordenadas
2D y tiles de 16×8. No se descodifican instrucciones AMD de imagen:
el filtro se traduce desde el mismo binario de buffers. No se acepta esta
opción para kernels con LDS, bucles o parámetros escalares adicionales.

```bat
build.bat --rdna2-probe --hsaco
build\bin\rdna2_night_textures.exe night-textures
python tools/rdna2/export_night_demo.py night-textures
```

El ejecutable auxiliar no modifica el benchmark principal y registra ambos
dispatches en la misma lista de comandos.
Entre pases solo hay una transición de la textura de escritura a lectura
de cómputo, sin copiar ni mapear el fotograma. Los dos readbacks se graban
después del segundo dispatch. La CI ejecuta aparte el flujo con buffers y
usa `--match-buffer` para cotejar cada píxel del original y del filtrado a
320×180. El caso 319×179 se coteja con el recorte exacto de esos mismos
fotogramas, para cubrir tiles parciales y filas con padding. Los PNG
exportados a tamaño completo deben coincidir byte por byte. La CI los
publica como `rdna2-night-textures`. Se sigue usando únicamente WARP.

## Escena 3D: buggy en un puesto de chatarra

El ejecutable auxiliar también puede rasterizar una malla low-poly original
a 640×360. La geometría usa cámara en perspectiva, normales e iluminación,
más un búfer de profundidad D32. Un pase de cielo y los shaders de vértices
y píxeles están escritos en HLSL nativo. La textura rasterizada pasa
directamente de render target a recurso de lectura del filtro traducido
desde RDNA 2, sin pasar por la CPU entre los pases.

```bat
build.bat --rdna2-probe --hsaco
build\bin\rdna2_night_textures.exe --3d night-3d
python tools/rdna2/export_night_demo.py night-3d
```

WARP es el único adaptador de la demo. Se cotejan los 230 400 píxeles
filtrados con la referencia CPU después de ejecutar ambos pases. La CI
publica el antes, el después y la comparación como `rdna2-night-3d`.
La cámara es fija y la demo exporta fotogramas, no es un juego interactivo.

## La escena 3D con instrucciones nativas de imagen RDNA 2

`night_grade_image.hsaco` es un ELF enlazado desde ensamblador gfx1030.
Contiene `image_load` y `image_store` reales con `dim:2D`, `dmask:0x1`
y coordenadas enteras. Esta ruta no usa la opción `--texture2d` de
reasignación de buffers. Valida metadatos de lectura/escritura, el
descriptor de kernel, la carga de ambos descriptores de recursos, las
coordenadas XY, el control de límites en ambos ejes y las esperas.

La ABI sintética vincula los dos argumentos de imagen a `t0` y `u0`;
el anfitrión Direct3D 12 usa vistas `R32_UINT` con un RGBA8 empaquetado
por texel. No se interpretan descriptores de textura de un juego, ni se
admiten filtrado, samplers, mips explícitos o formatos arbitrarios.

```sh
llvm-mc -triple amdgcn-amd-amdhsa -mcpu=gfx1030 -mattr=+wavefrontsize64 -filetype=obj tools/rdna2/night_grade_image.s -o night_grade_image.o
ld.lld -shared night_grade_image.o -o night_grade_image.hsaco
python tools/rdna2/translate.py --kernel night_grade_image night_grade_image.hsaco night_grade_image.hlsl
python tools/rdna2/test_image2d.py
```

```bat
build.bat --rdna2-probe --hsaco
build\bin\rdna2_night_textures.exe --3d-native-image night-native-image
python tools/rdna2/export_night_demo.py night-native-image
```

WARP compara los 230 400 píxeles filtrados contra la CPU; la CI comprueba
que los PNG coinciden byte por byte con la ruta anterior. El nuevo
dispatch del filtro incluye un grupo extra en cada eje para ejercitar
ambas comprobaciones de límites. El artefacto se llama
`rdna2-night-native-image`.

## Contorno espacial con el buggy en movimiento

`motion_edges.hsaco` se enlaza desde ensamblador gfx1030 y usa cinco
`image_load`: el píxel central y cuatro vecinos. El lector comprueba los
límites rectangulares, ambos descriptores, los cuatro clamps de las
coordenadas y la espera anterior a la aritmética. El efecto usa el canal
verde como aproximación al brillo y resalta un gradiente de 28 o más.
Usa un buffer de profundidad para la escena, pero el filtro no lee
profundidad ni historial: recalcula los bordes en cada fotograma.

```sh
llvm-mc -triple amdgcn-amd-amdhsa -mcpu=gfx1030 -mattr=+wavefrontsize64 -filetype=obj tools/rdna2/motion_edges.s -o motion_edges.o
ld.lld -shared motion_edges.o -o motion_edges.hsaco
python tools/rdna2/translate.py --kernel motion_edges motion_edges.hsaco motion_edges.hlsl
python tools/rdna2/test_motion_edges.py
```

```bat
build.bat --rdna2-probe --hsaco
build\bin\rdna2_night_textures.exe --3d-moving-outline motion-edges
```

Se valida primero una textura 5×4, con un borde plano no nulo para detectar
lecturas incorrectas en las esquinas. Después se comparan con la CPU los
640×360 píxeles de cada uno de ocho fotogramas en WARP. Se exige que cambien
tanto la escena como la máscara de contorno entre posiciones consecutivas.
El artefacto `rdna2-moving-outline` contiene las ocho comparativas.

## Prueba externa: exposición RGB de LuxCoreRender

El kernel [`LinearToneMap_Apply` de LuxCoreRender 2.6](https://github.com/LuxCoreRender/LuxCore/blob/c8f10e9ddf5171fa705782a3da3f48123f96a4cb/include/slg/film/imagepipeline/plugins/tonemaps/tonemap_linear_funcs.cl)
es código OpenCL de un motor de render de código abierto. Se conserva
el archivo original, sin cambios, en `third_party/luxcore`, con su
licencia Apache 2.0 y sus autores. El adaptador solo suministra
`get_global_id` e `isinf` sin ROCm y fija el grupo de pruebas a 128 hilos.

El lector valida la interfaz y la secuencia concreta emitida por Clang
19.1.7: índice y límites, direcciones de 12 bytes por píxel, condición
de omitir infinitos en rojo, tres multiplicaciones FP32 y escritura
en el mismo buffer. No es un traductor general de coma flotante. En WARP
se verifican 195 píxeles RGB32F por escala (×0,5 y ×1,75), los 61
centinelas de cada despacho y casos con infinitos, NaN y cero negativo.

```sh
clang --target=amdgcn-amd-amdhsa -mcpu=gfx1030 -mwavefrontsize64 -mcode-object-version=5 -nogpulib -cl-kernel-arg-info -x cl -O2 -c tools/rdna2/luxcore_linear_shim.cl -o luxcore_linear.o
ld.lld -shared luxcore_linear.o -o luxcore_linear.hsaco
python tools/rdna2/translate.py --kernel LinearToneMap_Apply luxcore_linear.hsaco luxcore_linear.hlsl
python tools/rdna2/test_luxcore_linear.py
```

```bat
build.bat --rdna2-probe --hsaco
build\bin\rdna2_night_textures.exe --luxcore-linear
```

## Desenfoque gaussiano de LuxCoreRender

El [OpenCL original del desenfoque gaussiano](https://github.com/LuxCoreRender/LuxCore/blob/c8f10e9ddf5171fa705782a3da3f48123f96a4cb/include/slg/film/imagepipeline/plugins/plugin_gaussianblur3x3_funcs.cl)
se conserva sin modificaciones con su licencia y sus autores. El adaptador
define únicamente los builtins/macros de acceso RGB y fija la forma del
grupo a 256×1×1, como hace el anfitrión original.

```sh
clang --target=amdgcn-amd-amdhsa -mcpu=gfx1030 -mwavefrontsize64 -mcode-object-version=5 -nogpulib -cl-kernel-arg-info -x cl -O2 -c tools/rdna2/luxcore_blur_shim.cl -o luxcore_gaussian.o
ld.lld -shared luxcore_gaussian.o -o luxcore_gaussian.hsaco
python tools/rdna2/translate.py --kernel GaussianBlur3x3FilterPlugin_FilterX luxcore_gaussian.hsaco blur_x.hlsl
python tools/rdna2/translate.py --kernel GaussianBlur3x3FilterPlugin_FilterY luxcore_gaussian.hsaco blur_y.hlsl
```

El lector descodifica registros, cargas, escrituras, aritmética FP32
y destinos de salto del binario, sin sustituir el kernel por un filtro
escrito a mano. Genera HLSL por bloques con un presupuesto de ejecución,
comprueba que cada salto llega al comienzo de una instrucción y rechaza
usos numéricos de EXEC. Los accesos al RGB se acotan de forma explícita.
El perfil admite solo este subconjunto sin comunicación entre hilos:
RGB32F, dimensiones de 2 a 4096 y peso normal positivo de 1/1024 a 1.
Las esperas de las lecturas del código nativo se traducen a lecturas
síncronas. No se afirma equivalencia bit a bit del recíproco FP32.

```bat
build.bat --rdna2-probe --hsaco
build\bin\rdna2_night_textures.exe --luxcore-blur
```

WARP encadena tres rondas de horizontal y vertical, como el motor, sin
pasar los fotogramas por la CPU entre los pases. Se verifican ambos
resultados finales contra un cálculo independiente en CPU, con tolerancia
absoluta de 1e-5, centinelas y un contador de fallos que debe quedar a cero.
Las pruebas usan 2×2, 17×11, 257×9 y 9×259, para cubrir lados, esquinas y
más de un grupo en cada orientación.

## Primer gráfico AMD PAL: vértices, píxeles y posprocesado

Además de los kernels AMDHSA, se admite un perfil gráfico acotado de
objetos AMD PAL gfx1030. LLVM compila los módulos originales de prueba
`camera_color_vs.ll` y `camera_color_ps.ll` como etapas `amdgpu_vs` y
`amdgpu_ps`, no como kernels de cómputo. El lector comprueba la etapa,
el símbolo y los límites de código en ELF. Para vértices decodifica
aritmética FP32 y exportaciones `pos0` y `param0`. Para píxeles enlaza
las dos fases de interpolación de `attr0` con `COLOR0` de Direct3D,
decodifica el empaquetado y exporta `mrt0` como un entero. No interpreta
un paquete de shaders ni recupera la interfaz de un juego.

```sh
llc -march=amdgcn -mcpu=gfx1030 -mattr=+wavefrontsize64 -filetype=obj tools/rdna2/camera_color_vs.ll -o camera_color_vs.o
llc -march=amdgcn -mcpu=gfx1030 -mattr=+wavefrontsize64 -filetype=obj tools/rdna2/camera_color_ps.ll -o camera_color_ps.o
python tools/rdna2/translate_graphics.py --stage vs --entry camera_color_vs camera_color_vs.o camera_vs.hlsl
python tools/rdna2/translate_graphics.py --stage ps --entry camera_color_ps camera_color_ps.o camera_ps.hlsl
```

```bat
build.bat --rdna2-probe --hsaco
build\bin\rdna2_night_textures.exe --3d-translated-graphics translated-graphics
```

La ruta experimental dibuja la malla del buggy y el puesto con color por
vértice y profundidad, limpia el fondo por función fija y ejecuta el
posprocesado RDNA 2 ya validado. En dos cámaras se compara la ruta
HLSL de referencia primero con solo el VS traducido y después con VS
y PS traducidos. Se exige igualdad de píxeles y que la cámara cambie
realmente el encuadre. La variante original con iluminación y cielo
HLSL no se modifica. Solo WARP; no es una conversión general de juegos.

## Prueba de juego: niebla de vkQuake

La captura usa [`basic.vert` y `basic_notex.frag` de vkQuake](https://github.com/Novum/vkQuake/tree/c7ed7272dd230175383b8870f9a6ef856febd903/Shaders)
del commit `c7ed7272dd230175383b8870f9a6ef856febd903`. Son los shaders de
la [ruta gráfica sin textura del juego](https://github.com/Novum/vkQuake/blob/c7ed7272dd230175383b8870f9a6ef856febd903/Quake/renderer/pipeline.c#L1284-L1289).
Los archivos originales y su licencia se conservan en
`third_party/vkquake`; el fixture binario es un derivado de ese shader.
Se usa una tubería Vulkan de captura RGBA8 y mezcla alfa: no se lanza la
aplicación ni se redistribuyen mapas o datos de Quake.

Con GLSLang y RADV 25.0.7, `RADV_FORCE_FAMILY=NAVI21` permite compilar los
dos shaders originales para gfx1030 sin usar hardware. La captura extrae
las palabras de máquina que imprime RADV mediante
`VK_KHR_pipeline_executable_properties`, incluidas repeticiones. La ruta
experimental de WARP usa un VS puente que proporciona el color y la W de
clip como coordenada de niebla. Solo el fragmento original se levanta a
HLSL. Ese lector valida interpolación, aritmética FP32, exponente y
exportación comprimida de dos pares FP16. El VS compilado usa, entre
otras cosas, estado NGG y cargas de vértices por descriptor; no está
soportado por el perfil PAL sencillo anterior.

```sh
glslangValidator -V --target-env vulkan1.2 -o quake.vert.spv tools/rdna2/third_party/vkquake/basic.vert
glslangValidator -V --target-env vulkan1.2 -o quake.frag.spv tools/rdna2/third_party/vkquake/basic_notex.frag
cc -std=c17 -O2 tools/rdna2/capture_vkquake.c -lvulkan -o capture_vkquake
MESA_SHADER_CACHE_DISABLE=true RADV_FORCE_FAMILY=NAVI21 ./capture_vkquake quake.vert.spv quake.frag.spv
python tools/rdna2/extract_radv_words.py quake-1-2.txt quake-fog.bin
python tools/rdna2/translate_radv_fog.py quake-fog.bin quake-fog.hlsl
```

```bat
build.bat --rdna2-probe --hsaco
build\bin\rdna2_night_textures.exe --vkquake-fog quake-fog
python tools/rdna2/export_night_demo.py quake-fog
```

La CI dibuja la escena de prueba con tres densidades (0, 0,045 y 0,085)
en WARP. Se comparan 230 400 píxeles por densidad con una referencia
HLSL de la fórmula GLSL, permitiendo una unidad de RGBA8 por canal para
las diferencias de redondeo del exportador FP16. Se exige además que
la niebla cambie visualmente el fotograma. El artefacto se llama
`rdna2-vkquake-fog`.

## Reproducir el binario o probar solo el decodificador

Los archivos `.bin` se ensamblaron con LLVM 19 y contienen solo la sección `.text`.
Para regenerar los otros casos, sustituye el archivo `.s` de entrada. Para LDS
usa `lds_swap_wave64.s` y añade `--group-size 128` al traducir: el tamaño del
grupo forma parte de la interfaz del fragmento, no está en los bytes de `.text`.
Para el caso global usa `global_lds_wave64.s` y añade también `--global-buffers`.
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
