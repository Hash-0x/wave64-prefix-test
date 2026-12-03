<h1 align="center">wave64-prefix-test</h1>

<p align="center">
  ¿Puede una GPU con ondas de 32 lanes comportarse como una de 64?<br>
  Pruebas de corrección y coste en Direct3D 12, valor por valor frente a la CPU.
</p>

<p align="center">
  <img alt="Direct3D: 12" src="https://img.shields.io/badge/Direct3D-12-2a78d6?style=flat-square">
  <img alt="HLSL: SM 6.0" src="https://img.shields.io/badge/HLSL-SM%206.0-2a78d6?style=flat-square">
  <img alt="C++: 17" src="https://img.shields.io/badge/C%2B%2B-17-2a78d6?style=flat-square">
  <img alt="Windows: 10 | 11" src="https://img.shields.io/badge/Windows-10%20%7C%2011-2a78d6?style=flat-square">
  <img alt="pruebas: 32/32 PASS" src="https://img.shields.io/badge/pruebas-32%2F32%20PASS-0ca30c?style=flat-square">
  <img alt="estado: en progreso" src="https://img.shields.io/badge/estado-en%20progreso-eb6834?style=flat-square">
  <a href="https://github.com/Hash-0x/wave64-prefix-test/actions/workflows/warp.yml"><img alt="WARP: pruebas automáticas" src="https://img.shields.io/github/actions/workflow/status/Hash-0x/wave64-prefix-test/warp.yml?branch=main&style=flat-square&label=WARP"></a>
  <a href="LICENSE"><img alt="licencia: MIT" src="https://img.shields.io/badge/licencia-MIT-2a78d6?style=flat-square"></a>
</p>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/hero-dark.svg">
  <img alt="Suma prefija de 64 unos: la ruta emulada sube de 0 a 63 como la CPU; la física reinicia en el índice 32" src="assets/hero-light.svg" width="880">
</picture>

<p align="center">
  <a href="README.md">English</a> · <b>Español</b>
</p>

<p align="center">
  <a href="#progreso">Progreso</a> ·
  <a href="#qué-falta-por-hacer">Qué falta</a> ·
  <a href="#cómo-funciona">Cómo funciona</a> ·
  <a href="#empezar">Empezar</a> ·
  <a href="#coste">Coste</a><br>
  <a href="#h2-memoria-y-streaming">H2</a> ·
  <a href="#h3-texturas">H3</a> ·
  <a href="#las-tres-juntas">Las tres</a> ·
  <a href="#conformidad-de-imagen">Imagen</a> ·
  <a href="#qué-demuestra-un-pass">Qué demuestra</a> ·
  <a href="#detalles">Detalles</a>
</p>

## Progreso

<p align="center">
  <picture><source media="(prefers-color-scheme: dark)" srcset="assets/tile1-dark.svg"><img alt="32 de 32 pruebas de ondas en PASS" src="assets/tile1-light.svg" width="200"></picture>
  <picture><source media="(prefers-color-scheme: dark)" srcset="assets/tile2-dark.svg"><img alt="594 de 594 errores a propósito vistos" src="assets/tile2-light.svg" width="200"></picture>
  <picture><source media="(prefers-color-scheme: dark)" srcset="assets/tile3-dark.svg"><img alt="1 048 576 valores por prueba" src="assets/tile3-light.svg" width="200"></picture>
  <picture><source media="(prefers-color-scheme: dark)" srcset="assets/tile4-dark.svg"><img alt="0 avisos de la capa de depuración" src="assets/tile4-light.svg" width="200"></picture>
</p>

<p align="center">
  <picture><source media="(prefers-color-scheme: dark)" srcset="assets/card1-dark.svg"><img alt="H1, ondas y sincronización: emular wave64 cuesta de 1,2 a 8,7 veces" src="assets/card1-light.svg" width="270"></picture>
  <picture><source media="(prefers-color-scheme: dark)" srcset="assets/card2-dark.svg"><img alt="H2, memoria y streaming: 48 MB por fotograma llegan desde un NVMe a 60 fps" src="assets/card2-light.svg" width="270"></picture>
  <picture><source media="(prefers-color-scheme: dark)" srcset="assets/card3-dark.svg"><img alt="H3, fidelidad de las texturas: BC6H y BC7 son exactos" src="assets/card3-light.svg" width="270"></picture>
</p>

### Conclusiones por ahora

- Con enteros, la emulación es idéntica bit a bit en todo lo probado.
- Con sumas de floats es determinista y precisa, pero no se puede garantizar que dé
  los mismos bits que el hardware original.
- Lo caro es la divergencia, sobre todo con bucles anidados en grupos de 256. Sin
  divergencia, emular suma, mínimo y máximo de floats cuesta solo ×1,2–×1,3.
- Con NaN, infinitos y denormales, la traducción reproduce una semántica fija, pero HLSL
  deja varios casos abiertos y los adaptadores difieren (ver «Qué demuestra un PASS»).
- Son programas sintéticos: apoyan que lo difícil está en las operaciones de onda y
  la sincronización, pero no lo demuestran.

<details>
<summary><b>Las tres hipótesis, en palabras</b></summary>

| Hipótesis | Estado | Qué se sabe |
|:--|:--|:--|
| **H1.** Lo difícil son las operaciones de onda y la sincronización | 🟡 En curso | Emulación correcta con enteros; el coste sube con la divergencia |
| **H2.** Lo que más pesa es la memoria y el streaming por PCIe | 🟡 En curso | Leer datos nuevos por PCIe cuesta ×19,6–19,7; por la cola de copia, subir texturas que el shader lee añade a la GPU 0,03 ms como mucho; desde un NVMe a 60 fps, 48 MB por fotograma llegan a tiempo y 64 MB no |
| **H3.** El problema es la fidelidad de los recursos (texturas, DCC, BCPack) | 🟡 En curso | BC6H y BC7 se decodifican exactos; BC1–BC5 se apartan del ideal hasta 7 pasos de 255 en la RTX y 1,65 en WARP; el filtrado, menos de 3/256 en los dos, pero el LOD de la RTX se aparta hasta 0,74 niveles; imitar BC1 y el filtro en el shader cuesta hasta x6,5, y pasarlo a BC7 casi nada, con 1 paso de error en bloques de 4 colores |

</details>

<details>
<summary><b>Todas las pruebas de ondas, una a una</b></summary>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/progress-dark.svg">
  <img alt="32 de 32 pruebas ejecutadas en PASS y 594 de 594 errores detectados por la GPU. Falta contrastar con ondas de 64 reales" src="assets/progress-light.svg" width="880">
</picture>

| Prueba | Grupos | RTX 4070 SUPER | WARP | Coste frente a la física |
|:--|:-:|:-:|:-:|:-:|
| Suma exclusiva, enteros | 64 / 256 | ✅ 100/100 | ✅ 3/3 | las barreras, ×1,5 / ×1,8 |
| Divergencia (`if`/`else` y bucle) | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×3,6 / ×4,7 |
| Bucles anidados | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×3,8 / ×6,4 |
| Tres niveles de bucle con `return` | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×4,6 / ×8,7 |
| Floats: suma, mínimo, máximo, punto fijo | 64 / 256 | ✅ 100/100 | ✅ 3/3 | sin base comparable |
| Floats con divergencia | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×3,2 / ×3,4 |
| Floats en bucles anidados | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×2,8 / ×3,9 |
| NaN, infinitos y ±0, con denormales conservados | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×1,3 / ×1,2 |
| Lo mismo, con denormales a cero | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×1,3 / ×1,2 |
| Lo mismo, en `float16_t` | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×1,2 / ×1,2 |
| Esos casos con divergencia, denormales conservados | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×1,7 / ×1,6 |
| Esos casos con divergencia, denormales a cero | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×1,7 / ×1,7 |
| Esos casos con divergencia, en `float16_t` | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×1,5 / ×1,4 |
| Esos casos en bucles anidados, denormales conservados | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×1,7 / ×1,7 |
| Esos casos en bucles anidados, denormales a cero | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×1,7 / ×1,7 |
| Esos casos en bucles anidados, en `float16_t` | 64 / 256 | ✅ 100/100 | ✅ 3/3 | ×1,4 / ×1,5 |

✅ indica ejecuciones con PASS, con el driver 32.0.16.2124. La capa de depuración de D3D12
no da errores ni avisos en la GPU ni en WARP. WARP es el adaptador por
software de Microsoft. En «Errores detectados» y «Coste», la primera cifra es de grupos
de 64 y la segunda de 256. Cuatro de los 594 errores solo se detectan a veces (ver «Sensibilidad»). No cuenta la salida del bucle por onda individual, que no se ha
ejecutado en la GPU.

</details>

## Qué falta por hacer

Lo que se podía hacer solo con este PC está terminado. Lo demás necesita hardware, una descarga o empezar algo grande:

<table>
<tr>
<th width="440">🟡 Necesita algo más</th>
<th width="440">⚪ Sin empezar</th>
</tr>
<tr valign="top">
<td>

- [ ] Contrastar la referencia<br><sub>otra GPU, que admita ondas de 64: <a href="https://github.com/Hash-0x/wave64-prefix-test/issues/new?template=gpu-results.yml">¿puedes ayudar?</a></sub>
- [ ] Detectar la salida por onda individual<br><sub>puede colgar la GPU</sub>
- [ ] H2 con VRAM escrita por la CPU<br><sub>activar Resizable BAR en la BIOS</sub>
- [ ] H2 con DirectStorage<br><sub>descargar su SDK</sub>
- [ ] Repetir los tiempos del fotograma<br><sub>con la gráfica libre</sub>

</td>
<td>

- [ ] Traducir desde binarios RDNA 2
- [ ] H3: DCC y BCPack

</td>
</tr>
</table>

## Cómo funciona

```mermaid
flowchart LR
    I["Datos sintéticos<br>semilla fija"] --> CPU["Referencia en CPU<br>onda de 64 lanes"]
    I --> L["Ruta emulada<br>groupshared + barreras"]
    I --> F["Ruta física<br>wave intrinsics"]
    CPU --> C{"¿Iguales,<br>valor por valor?"}
    L --> C
    C -- sí --> P["PASS · código 0"]
    C -- no --> X["FAIL · código 1"]
    F -. "solo diagnóstico" .-> R["Valida el modelo de CPU<br>con las ondas reales"]
```

- **Ramas:** se convierten en predicados, para que todos los hilos alcancen todas las barreras.
- **Bucles:** terminan por votación de todo el grupo, no de cada onda.
- **Operaciones de onda:** se reconstruyen con `groupshared`, atómicos y barreras, sin depender del ancho ni del orden de las lanes físicas.

## Empezar

Necesitas Windows 10 u 11 y Visual Studio 2022 Build Tools con **Desarrollo para el
escritorio con C++**. `build.bat` localiza las herramientas con `vswhere`:

```powershell
.\build.bat
.\build\bin\wave64_prefix_test.exe
```

En cada cambio, GitHub Actions lo compila y pasa las 32 pruebas y `--bc`, `--filter`, `--emulate`, `--lod`, `--raster`,
`--output` y `--cache` en WARP. Allí no hay GPU: ni resultados de la RTX, ni tiempos, ni capa de depuración.

**Pruébalo en tu gráfica:** [manda los resultados](https://github.com/Hash-0x/wave64-prefix-test/issues/new?template=gpu-results.yml). El formulario, en inglés, trae los comandos y de dónde
descargarlo ya compilado, sin Visual Studio. Las AMD con ondas de 64 lanes son las que más ayudan.

Para compartir un resumen de las pruebas de ondas, ejecuta
`wave64_prefix_test.exe --report wave-report.json`. Sobrescribe el archivo si existe
y no se combina con los modos separados de texturas, streaming o renderizado.
Registra el adaptador y el driver (si está disponible) y separa el veredicto emulado
del resultado nativo (`pass`, `fail`, `skipped` o `error`).
`hardware_reference_match: true` significa que la suma prefija de la wave64 física
coincidió con la referencia lógica en CPU, no que el resto de las pruebas se hiciera
con wave64 nativa. Un adaptador por software como WARP no cuenta como validación en
hardware. El resultado nativo sigue siendo diagnóstico: no cambia el código de salida.

<details>
<summary><b>Opciones y códigos de salida</b></summary>

```
wave64_prefix_test.exe [--adapter N] [--shaders DIR] [--debug] [--bench] [--stream] [--disk DIR] [--bc] [--filter] [--emulate]
                       [--frame] [--lod] [--raster]
                       [--output] [--cache DIR] [--report ARCHIVO]
  --adapter N   índice del adaptador en la lista impresa (por defecto, el primero de hardware)
  --shaders DIR carpeta con los .cso (por defecto, bin\shaders junto al .exe)
  --debug       activa la capa de depuración de D3D12 y muestra sus mensajes (requiere "Graphics Tools" de Windows)
  --bench       mide los tiempos de GPU tras la prueba; no cambia el código de salida
  --stream      en lugar de las pruebas, mide la memoria y el streaming (H2); unos 40 s
  --disk DIR    en lugar de las pruebas, mide el streaming desde disco (H2) con un archivo
                temporal de 2 GB en DIR; menos de 2 minutos en un NVMe
  --bc          en lugar de las pruebas, compara las texturas BC con la CPU (H3)
  --filter      en lugar de las pruebas, compara el filtrado con la CPU (H3)
  --emulate     en lugar de las pruebas, mide el coste de imitar a otra GPU (H3)
  --frame       en lugar de las pruebas, mide H1, H2 y H3 en un fotograma; unos 2 minutos
  --lod         en lugar de las pruebas, compara el LOD y el anisótropo con la CPU (H3)
  --raster      en lugar de las pruebas, compara el rasterizado con la CPU
  --output      en lugar de las pruebas, compara formatos de salida, mezcla, composición y profundidad
  --cache DIR   en lugar de las pruebas, carga pipelines que otro proceso guardó en DIR; de 3 a 5 minutos
```

| Código | Significado |
|---|---|
| 0 | Las rutas lógicas (suma, divergencia, bucles anidados, tres niveles con `return`, floats, floats con divergencia, floats en bucles anidados y casos especiales, en grupos de 64 y 256) coinciden con la CPU en los 1 048 576 valores de cada una (PASS) |
| 1 | Alguna ruta lógica discrepa de la CPU (FAIL) |
| 2 | Error de configuración (sin dispositivo, sin SM 6.0, shader no encontrado, etc.) o, con `--debug`, algún error de la capa de depuración |

</details>

<details>
<summary><b>Requisitos completos</b></summary>

- Windows 10 (1803 o posterior) o Windows 11, con una GPU y un driver compatibles con D3D12 y Shader Model 6.0.
- Visual Studio 2022 Build Tools con la carga de trabajo **Desarrollo para el escritorio con C++**. Incluye MSVC, el Windows SDK (que trae `dxc.exe` y `dxil.dll`) y "Herramientas de CMake de C++ para Windows".
- La ruta nativa necesita además que el runtime de D3D12 y el driver admitan SM 6.6. Si no, se registra como OMITIDA y la prueba principal se ejecuta igual.
- Los casos especiales necesitan SM 6.2 y, para `float16_t`, un adaptador que lo admita. Si no, se registran como OMITIDOS.

</details>

<details>
<summary><b>Compilar con CMake</b></summary>

Probado con CMake 4.4.4 y Visual Studio 2022 Build Tools. Los 75 shaders salen idénticos
byte a byte a los de `build.bat`, y el programa queda en la misma carpeta:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\bin\wave64_prefix_test.exe
```

Si no encuentra `dxc.exe`, o quieres otra versión, añade al primer comando
`-DDXC_EXECUTABLE="C:\ruta\dxc.exe"`. Evita carpetas bajo `AppData`: MSBuild no sigue ahí las
dependencias y recompila todos los shaders cada vez.

</details>

## Coste

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/cost-dark.svg">
  <img alt="Coste frente a la ruta física. Divergencia: 3,6 con grupos de 64 y 4,7 con 256. Bucles anidados: 3,8 y 6,4. Tres niveles con return: 4,6 y 8,7. Floats con divergencia: 3,2 y 3,4. Floats en bucles anidados: 2,8 y 3,9. Casos especiales: 1,3 y 1,2. Especiales con divergencia: 1,7 y 1,6. Especiales anidados: 1,7 y 1,7" src="assets/cost-light.svg" width="880">
</picture>

> [!NOTE]
> La comparación es orientativa: la ruta física calcula otro resultado y sus bucles
> pueden hacer otro número de iteraciones.

<details>
<summary><b>Tablas de tiempos y método de medida</b></summary>

Timestamps de GPU alrededor de 16 dispatches por intervalo, 50 repeticiones de
calentamiento y 100 medidas, con el orden de las rutas rotando y una lista de
comandos por repetición. En NVIDIA los
timestamps avanzan a saltos de ~1 us aunque la frecuencia declarada sea mayor;
por eso no se mide un solo dispatch.

Medido en una RTX 4070 SUPER (driver 32.0.16.2124), 16 384 grupos, mediana por
dispatch en 5 ejecuciones:

| Ruta | us por dispatch |
|---|---|
| Lógica de 64 con barreras | 17,0–19,7 |
| Lógica de 64 sin barreras (resultado incorrecto) | 11,4–12,8 |
| Física (`WavePrefixSum`) | 25,8–28,9 |
| Lógica de 64 en grupos de 256, con barreras | 21,5–21,6 |
| Lógica de 64 en grupos de 256, sin barreras (resultado incorrecto) | 12,2 |

Con barreras, el dispatch tarda unas **1,5 veces** lo que sin ellas (x1,49–x1,54, entre +5,6 y +6,9 us).
En grupos de 256 la proporción sube a **x1,77** (+9,3 us).

- La base es la misma ruta sin barreras, no la física: `WavePrefixSum` sale más
  lenta que la ruta lógica en esta GPU, y restarla daría un coste negativo.
- La cifra incluye también las optimizaciones que el driver puede hacer al no
  haber barreras. Es una aproximación, no el coste aislado de la instrucción.
- El tiempo absoluto varía ~15 % con la frecuencia de la GPU; la proporción es
  más estable. `ID3D12Device::SetStablePowerState(TRUE)` lo reduciría, pero exige
  el modo desarrollador de Windows.

#### Divergencia

Mediana por dispatch de 1 048 576 hilos, en 5 ejecuciones:

| Ruta | us por dispatch | Frente a la física |
|---|---|---|
| 64 hilos lógicos, grupos de 64 | 57,3–57,4 | x3,6 |
| 64 hilos lógicos, grupos de 256 | 74,7–74,8 | x4,7 |
| Física (ondas de 32) | 15,9 | x1 |

- Pasar de 64 a 256 cuesta x1,30, pero no todo son las barreras más anchas. La
  versión de 64 con los índices sin simplificar (`gi / 64`, `gi % 64`) tarda
  70,3–70,6 us, así que unos 13 us vienen de ahí y solo unos 4–5 us del resto.
- La comparación con la física es orientativa: da otro resultado y su bucle puede
  hacer otro número de iteraciones.

#### Bucles anidados

| Ruta | us por dispatch | Frente a la física |
|---|---|---|
| 64 hilos lógicos, grupos de 64 | 142,9–143,4 | x3,8 |
| 64 hilos lógicos, grupos de 256 | 228,4–242,6 | x6,1–x6,5 |
| Física (ondas de 32) | 37,4–37,5 | x1 |

- Pasar de 64 a 256 cuesta entre x1,60 y x1,69, más que sin anidar (x1,30). Con los índices sin
  simplificar, la versión de 64 tarda 168–180 us, así que aquí la mayor parte de la
  diferencia no viene de los índices. No se ha separado cuánto es por las barreras
  más anchas y cuánto por esperar en cada bucle a la onda más lenta de las cuatro.

#### Tres niveles con return

| Ruta | us por dispatch | Frente a la física |
|---|---|---|
| 64 hilos lógicos, grupos de 64 | 217,6–230,7 | x4,6 |
| 64 hilos lógicos, grupos de 256 | 405,6–420,3 | x8,5–x8,8 |
| Física (ondas de 32) | 47,7–47,9 | x1 |

#### Floats

| Ruta | us por dispatch | Frente a la física |
|---|---|---|
| Floats, grupos de 64 | 26,8–26,9 | no comparable |
| Floats, grupos de 256 | 26,1 | no comparable |
| Floats con divergencia, grupos de 64 | 107,4–107,7 | x3,2 |
| Floats con divergencia, grupos de 256 | 116,3–116,6 | x3,4 |
| Floats con divergencia, física (ondas de 32) | 33,8–33,9 | x1 |
| Floats en bucles anidados, grupos de 64 | 203,0–203,4 | x2,8 |
| Floats en bucles anidados, grupos de 256 | 283,3–283,9 | x3,9 |
| Floats en bucles anidados, física (ondas de 32) | 73,0–73,2 | x1 |

- `float_wave.cso` solo calcula la suma, así que no sirve de base para `floats.hlsl`. La
  base comparable es la de los casos especiales, donde la física hace el mismo trabajo:

| Ruta | us por dispatch | Frente a la física |
|---|---|---|
| Casos especiales, grupos de 64 | 19,4–19,5 | x1,27 |
| Casos especiales, grupos de 256 | 18,8–18,9 | x1,23 |
| Casos especiales, física (ondas de 32) | 15,2–15,4 | x1 |
| Denormales a cero, 64 / 256 / física | 19,4 / 18,8 / 15,4 | x1,26 / x1,23 |
| `float16_t`, 64 / 256 / física | 19,3 / 18,6 / 15,8 | x1,22 / x1,18 |
| Con divergencia, denormales conservados, 64 / 256 / física | 109,7 / 108,3 / 65,8 | x1,67 / x1,65 |
| Con divergencia, denormales a cero, 64 / 256 / física | 115,9 / 114,7 / 68,7 | x1,69 / x1,67 |
| Con divergencia, `float16_t`, 64 / 256 / física | 111,4 / 109,1 / 76,1 | x1,46 / x1,43 |
| En bucles anidados, denormales conservados, 64 / 256 / física | 249,8 / 261,1 / 149,9 | x1,67 / x1,74 |
| En bucles anidados, denormales a cero, 64 / 256 / física | 271,6 / 277,4 / 160,8 | x1,69 / x1,72 |
| En bucles anidados, `float16_t`, 64 / 256 / física | 255,6 / 263,4 / 180,9 | x1,41 / x1,46 |

- La física de divergencia calcula otro resultado y no escribe el mínimo: la
  comparación es orientativa.

</details>

## H2: memoria y streaming

`--stream` mide lo que cambia al pasar de la memoria unificada de una consola a una VRAM
separada por PCIe. Las cifras son de la RTX 4070 SUPER (PCIe 4.0 x16), sin capa
de depuración: seis ejecuciones para los datos dinámicos y tres para las texturas.

### Datos dinámicos

El mismo shader lee 4 MB nuevos en cada dispatch:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/pcie-dark.svg">
  <img alt="Leer 4 MB de datos nuevos: 16,4 us desde la VRAM, 189,4–190,5 copiándolos antes y 321,5–322,6 directos por PCIe" src="assets/pcie-light.svg" width="880">
</picture>

<details>
<summary><b>Tabla con todas las cifras</b></summary>

| De dónde los lee | us por dispatch (p50) | p99 | Frente a VRAM |
|---|---|---|---|
| VRAM, ya residentes | 16,4 | 17,4 | x1 |
| Memoria de CPU, por PCIe | 321,5–322,6 | 338,9–384,0 | **x19,6–19,7** |
| Memoria de CPU, copiados antes a VRAM | 189,4–190,5 | 191,5–201,7 | x11,6 |
| VRAM escrita por la CPU (`GPU_UPLOAD`) | no medido | — | Resizable BAR está desactivado |

</details>

### Texturas

Cada fotograma sube teselas de 64 KB a una textura de 64 capas de 4 MB, un shader
lee 16 capas (64 MB) y la GPU ejecuta 70 dispatches de divergencia. Se lee lo recién subido, con
tres políticas:

- **Directa:** la copia va en la misma cola que la lectura, justo antes.
- **Copia, mismo fotograma:** la copia va en una cola aparte y la principal espera a que acabe.
- **Copia, siguiente:** lo mismo, pero se lee lo que subió el fotograma anterior.

Tiempos en milisegundos. El de GPU no incluye la espera a la cola de copia; el de fotograma, sí:

<details>
<summary><b>Tabla con todas las cifras</b></summary>

| MB por fotograma | Política | GPU p50, carga física | GPU p50, carga emulada | Fotograma p50 / p99, física | Fotograma p50 / p99, emulada |
|---|---|---|---|---|---|
| 0 | — | 1,36–1,37 | 4,29 | 1,4 / 1,5–1,6 | 4,3 / 4,5–4,6 |
| 4 | directa | 1,56–1,57 | 4,49 | 1,6 / 1,8 | 4,5 / 4,7–4,8 |
| 16 | directa | 2,09–2,13 | 5,02 | 2,1 / 2,4–3,3 | 5,0 / 5,2–5,3 |
| 64 | directa | 4,19–4,20 | 7,16–7,18 | 5,4–5,5 / 7,1–7,8 | 7,2 / 7,7–9,2 |
| 4 | copia, mismo fotograma | 1,37 | 4,29 | 1,4 / 1,5–1,6 | 4,3 / 4,5–4,6 |
| 16 | copia, mismo fotograma | 1,38 | 4,29 | 1,4 / 1,8–2,0 | 4,3 / 4,5–4,7 |
| 64 | copia, mismo fotograma | 1,36 | 4,29 | 5,4–5,5 / 7,1–7,2 | 5,4 / 7,1–7,6 |
| 4 | copia, siguiente | 1,37 | 4,29–4,30 | 1,4 / 1,5–1,6 | 4,3 / 4,5–4,6 |
| 16 | copia, siguiente | 1,38 | 4,29–4,30 | 1,4–1,5 / 1,8–2,6 | 4,3 / 4,4–4,5 |
| 64 | copia, siguiente | 1,38–1,39 | 4,30–4,31 | 5,4–5,5 / 6,9–8,1 | 5,4 / 7,2–8,0 |

</details>

- **La GPU:** por la cola directa cada MB cuesta unos 0,04 ms (23 GB/s). Por la de copia, el
  tiempo de GPU sube como mucho 0,03 ms, aunque el shader lea lo que se acaba de subir.
- **Esperar un fotograma más no se nota:** con tres fotogramas en vuelo, leer en el mismo o en el
  siguiente da los mismos tiempos en estos tamaños.
- **El fotograma:** con 64 MB lo limita la CPU, que tarda unos 5,4 ms en escribir los datos. Ahí
  aparecen los picos: el p99 llega a 1,1–1,5 veces el p50 (hasta 1,7 con 16 MB y carga física).
- **Frente a H1:** emular la divergencia añade 2,9 ms a este fotograma; subir 64 MB por la cola
  directa, 2,8–2,9 ms; subirlos por la de copia, casi nada en la GPU.
- **Conclusión por ahora:** con una cola de copia, el streaming no domina. Lo que sí lo haría es
  traducir al pie de la letra «la CPU escribe y la GPU lee», normal en memoria unificada.

<details>
<summary><b>Cómo se comprueba</b></summary>

El shader suma cada tesela que lee y la CPU compara, fotograma a
fotograma, con lo que tocaba ver: 8 417 280 teselas por ejecución y 0 mal en las cuatro, una de
ellas con la capa de depuración (0 errores y 0 avisos). De nueve errores a propósito:

- Cinco de datos (teselas traspuestas, sin copiar, con datos viejos, o rango u origen
  desplazados) fallan en las 18 combinaciones que suben datos.
- Leer antes de que acabe la copia, por quitar la espera o por leer un fotograma antes, falla
  con 16 y 64 MB; con 4 MB la copia acaba antes de la lectura.
- Compartir el búfer de subida entre fotogramas falla siempre por la cola directa. Por la de
  copia no siempre se ve: la copia acaba antes de que la CPU lo sobrescriba.
- Quitar la espera de «siguiente» no se ve a esta velocidad. Repitiendo seis veces cada copia
  para que dure más que el fotograma, sí; y el búfer compartido, en todas las combinaciones.

</details>

> [!NOTE]
> Es sintético: el shader lee con `Load`, sin filtrado, mips ni texturas comprimidas; no hay
> descompresión, y el fotograma es corto. No se ha ejecutado en WARP, donde no tendría sentido
> medir PCIe.

### Disco

`--disk DIR` crea en esa carpeta un archivo de 2 GB con 32 768 teselas distintas, lo lee
sin la caché de Windows y sin copias intermedias, del SSD al búfer de subida, y Windows lo borra al
cerrarse. Son tres ejecuciones en un NVMe PCIe 3.0 (Crucial P3) con el 1 % libre. Lecturas al azar:

| Lote | ms, p50 / p99 | ms de CPU al pedirlo, p50 | GB/s |
|---|---|---|---|
| 1 lectura de 64 KB | 0,15–0,35 / 0,29–2,60 | 0,01–0,02 | 0,1–0,4 |
| 64 de 64 KB (4 MB) | 1,38–1,41 / 1,79–1,92 | 0,42–0,48 | 2,9 |
| 1024 de 64 KB (64 MB) | 19,79–20,12 / 20,76–22,80 | 8,31–8,59 | 2,8–3,4 |
| 16 de 4 MB (64 MB) | 19,56–19,58 / 20,17–20,98 | 2,99–3,14 | 3,4 |

El mismo fotograma de antes, a 60 fps (16,67 ms), con teselas al azar, la carga emulada y la cola
de copia. «Tarde» cuenta los fotogramas que se pasan más de un 5 %, de 399:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/disk-dark.svg">
  <img alt="Fotogramas tarde de 399: casi ninguno hasta 48 MB; con 64 MB, 399 leyendo en el mismo fotograma y 116–133 con 2 fotogramas de antelación" src="assets/disk-light.svg" width="880">
</picture>

<details>
<summary><b>Tabla con todas las cifras</b></summary>

| MB por fotograma | Origen | ms de CPU al pedir | ms de espera al disco, p50 / p99 | ms por fotograma, p50 / p99 | Tarde |
|---|---|---|---|---|---|
| 4 | memoria | — | — | 16,7 / 16,7 | 0–1 |
| 4 | disco, mismo fotograma | 0,5–0,6 | 0,9 / 1,2–1,3 | 16,7 / 16,7 | 0–1 |
| 4 | disco, 2 fotogramas antes | 0,5 | 0,0 / 0,1 | 16,7 / 16,7 | 0 |
| 16 | memoria | — | — | 16,7 / 16,7 | 0 |
| 16 | disco, mismo fotograma | 2,1–2,3 | 2,8–2,9 / 3,5–3,6 | 16,7 / 16,7 | 0 |
| 16 | disco, 2 fotogramas antes | 2,1 | 0,1–0,2 / 0,3 | 16,7 / 16,7 | 0 |
| 48 | memoria | — | — | 16,7 / 16,7 | 0 |
| 48 | disco, mismo fotograma | 6,5–6,6 | 8,3–8,5 / 9,8–10,0 | 16,7 / 16,7–18,1 | 2–6 |
| 48 | disco, 2 fotogramas antes | 6,4–6,8 | 0,6 / 1,0–1,5 | 16,7 / 16,7 | 0–1 |
| 64 | memoria | — | — | 16,7 / 16,7 | 0 |
| 64 | disco, mismo fotograma | 8,9–9,0 | 10,9–11,0 / 12,3–13,0 | 20,6–20,7 / 22,4–22,9 | 399 |
| 64 | disco, 2 fotogramas antes | 8,8–9,1 | 1,1–2,3 / 25,6–27,8 | 16,7 / 34,7–38,4 | 116–133 |

</details>

- **El disco es el cuello de botella, no PCIe:** da 3,4 GB/s y PCIe, 23 GB/s.
- **El límite:** a 60 fps caben unos 54 MB por fotograma. Con 48 casi todo llega a tiempo; con 64,
  todos los fotogramas llegan tarde si se lee en el mismo. Sony anuncia 5,5 GB/s para la PS5.
- **Pedir con antelación:** hacerlo 2 fotogramas antes quita casi toda la espera hasta 48 MB, a
  cambio de acertar con 33 ms de adelanto. Con 64 MB llegan tarde menos, pero con tirones mayores:
  p99 de 34,7–38,4 ms frente a 22,4–22,9. Probablemente el disco no atiende las peticiones en orden.
- **La CPU también cuenta:** pedir 1024 lecturas cuesta 8,3–8,6 ms, unos 8 us cada una; con
  lecturas de 4 MB, 3,0–3,1 ms. Aquí lo paga el hilo del fotograma.
- **Frente a H1:** emular la divergencia añade 2,9 ms; leer 16 MB en el mismo fotograma, unos 5 ms
  entre pedir y esperar. Desde disco, el streaming sí pesa más.

<details>
<summary><b>Cómo se comprueba</b></summary>

Cada ejecución comprueba 5 624 064 teselas, 0 mal en las cuatro (una con la capa de depuración, 0
errores y 0 avisos). De seis errores a propósito:

- Cuatro de datos (tesela vecina, destino cambiado, un byte alterado o lecturas saltadas) fallan en
  las 8 combinaciones con disco.
- Esperar al disco después de enviar la copia falla siempre al leer en el mismo fotograma; con 2
  de antelación, solo con 48 y 64 MB, porque con menos los datos ya habían llegado.
- No dejar sitio en el anillo para las lecturas adelantadas no se ve a 60 fps, porque la copia
  anterior ya ha acabado. Sin ritmo y repitiendo seis veces cada copia, falla con cualquier tamaño.

Quitar la marca que evita la caché de Windows sube la lectura de 4 MB a 6,0 GB/s: las cifras
anteriores salen del SSD y no de la memoria.

</details>

> [!NOTE]
> El archivo está recién escrito, y en un SSD QLC los datos antiguos pueden leerse más despacio. No
> hay DirectStorage ni descompresión en GPU, y la segunda ejecución midió más lentas las lecturas
> sueltas, seguramente por otra actividad. En un SSD externo por USB, que leía a 41 MB/s, se paró a
> los 10 minutos sin acabar. Sin explicar: en una prueba sin ritmo de 60 fps, la carga física con 64
> MB de disco subía de 1,35 a 2,3–2,5 ms de GPU, y la emulada apenas cambiaba.

## H3: texturas

### Formatos BC

`--bc` sube texturas comprimidas en bloques, las lee sin filtrar en un shader y compara los bits con
una referencia de CPU: 262 144 bloques por formato (4 194 304 texeles). BC4 y BC5 cubren todos los
pares de extremos con todos los índices; BC6H y BC7, todos los modos, incluidos los reservados. Tarda
unos 3 segundos. El error es en 1/255 (1/127 con signo) frente a la interpolación ideal:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/bc-dark.svg">
  <img alt="Error máximo al decodificar BC: hasta 7,09 pasos en la RTX y 1,65 en WARP; 0 en BC6H y BC7" src="assets/bc-light.svg" width="880">
</picture>

<details>
<summary><b>Tabla con todas las cifras</b></summary>

| Formato | RTX: error máx. | RTX: a más de 1 | La RTX es idéntica a | WARP: error máx. | WARP: a más de 1 |
|---|---|---|---|---|---|
| BC1 | 5,40 | 16,0 % | fórmula de NVIDIA de rgbcx | 1,65 | 8,0 % |
| BC2 | 5,40 | 32,6 % | fórmula de NVIDIA de rgbcx | 1,65 | 15,7 % |
| BC3 | 6,60 | 43,5 % | la misma, con la alfa ajustada aquí | 1,65 | 15,8 % |
| BC4 UNORM | 6,75 | 21,7 % | modelo ajustado aquí | 0,003 | 0 % |
| BC4 SNORM | 7,09 | 24,1 % | modelo ajustado aquí | 0,004 | 0 % |
| BC5 UNORM | 6,75 | 38,6 % | modelo ajustado aquí | 0,003 | 0 % |
| BC5 SNORM | 7,09 | 42,3 % | modelo ajustado aquí | 0,004 | 0 % |
| BC6H UF16 y SF16 | **0** | 0 % | referencia exacta | **0** | 0 % |
| BC7 | **0** | 0 % | referencia exacta | **0** | 0 % |

«Idéntica» es el 100 % de los texeles, bit a bit, con los cuatro canales. Las fórmulas de NVIDIA y AMD
son las que publica [rgbcx](https://github.com/richgel999/bc7enc_rdo/blob/master/rgbcx.cpp).

</details>

- **BC6H y BC7 no son un problema:** la especificación pide exactitud y los dos adaptadores la
  cumplen, con una referencia escrita aparte.
- **BC1 a BC5 sí dependen del fabricante:** en bloques al azar, la RTX se aparta hasta 7 pasos del
  ideal, porque interpola con pesos aproximados. Para b, BC4 y BC5 usan 36, 72, 112, 144, 184 y 220
  de 256 (el ideal es 36,6; 73,1; 109,7; 146,3; 182,9 y 219,4), o 48, 96, 160 y 208 con seis valores
  (51,2; 102,4; 153,6 y 204,8). WARP trunca el ideal a 16 bits en BC4 UNORM.
- **Frente a AMD:** con su fórmula de rgbcx, la RTX da otro valor en el 30,6 % de los texeles
  de BC1 y el 46,2 % de los de BC2, hasta 4 pasos, y difiere en más de uno en el 10,0 % y el 20,3 %.
- **Con extremos parecidos casi no se nota:** la diferencia con AMD no pasa de 1 paso si distan como
  mucho 22 de 31 en rojo y azul, o 18 de 63 en verde.
- **Un caso ambiguo:** con extremos con signo -127 y -128, el índice 7 vale 1 en la RTX y -1 en WARP,
  según se saturen antes o después de compararlos. Ese par no cuenta en el veredicto.

<details>
<summary><b>Qué da PASS y cómo se comprueba</b></summary>

**Qué da PASS:** BC6H y BC7 idénticos a la referencia, y BC1 a BC5 a menos de 8 pasos del ideal, un
margen propio que solo descarta errores gruesos. Los diez formatos pasan en la RTX y en WARP: 100
ejecuciones iguales en la GPU y 3 en WARP, con 0 errores y 0 avisos de la capa de depuración.

De 6323 errores metidos uno a uno en las tablas (particiones, anclas, pesos, modos, orden de los bits
de BC6H y modelo de NVIDIA) se detectan 6264. Los 59 restantes no cambian ningún valor: 51 anclas que
piden un bit fuera del bloque, que aquí vale cero, y 8 pesos de la alfa de BC3 que el redondeo
absorbe. Otros ocho errores (siete en el programa y uno en el shader) dan FAIL en los dos adaptadores.

</details>

> [!NOTE]
> Los bloques son al azar, no imágenes: exageran la distancia entre extremos. La fórmula de AMD no se
> ha comprobado en una GPU AMD, ni se sabe cómo interpola la consola BC3, BC4 y BC5. No se han mirado
> sRGB ni las texturas BC filtradas, y el modelo de NVIDIA solo se ha ajustado en esta RTX.

### Filtrado

`--filter` filtra una textura de 64 x 64 con 7 niveles en coordenadas y LOD al azar, con
los cinco modos de direccionamiento, y compara con la CPU: 262 144 muestras por combinación de
formato, filtro y modo, unos 3 segundos. El error, máximo / medio, es en 1/256 del mayor texel que
interviene, frente al filtrado ideal:

| Formato | RTX, punto | RTX, bilineal | RTX, trilineal | Idéntica al modelo de la RTX | WARP, bilineal | WARP, trilineal |
|---|---|---|---|---|---|---|
| R8 UNORM | 0 | 1,38 / 0,10 | 1,84 / 0,22 | 100 % | 1,65 / 0,15 | 1,53 / 0,15 |
| R16 UNORM | 0 | 1,41 / 0,10 | 1,89 / 0,20 | 100 % | 1,62 / 0,15 | 1,62 / 0,14 |
| R16 FLOAT | 0 | 1,54 / 0,16 | 2,24 / 0,28 | 100 % | 1,89 / 0,23 | 2,00 / 0,19 |
| R32 FLOAT | 0 | 1,56 / 0,17 | 2,38 / 0,28 | 100 % | 1,89 / 0,24 | 2,01 / 0,19 |
| RGBA8 SRGB | 1,39 | 2,79 / 0,33 | 2,89 / 0,34 | 100 % | 1,81 / 0,19 | 1,72 / 0,18 |

- **La diferencia es pequeña pero no nula:** con 8 bits para los pesos, solo el 41 % de los resultados
  bilineales y el 22 % de los trilineales de la RTX son iguales al ideal (menos aún en sRGB).
- **Cada adaptador redondea distinto:** la RTX redondea las coordenadas a 8 bits y WARP las trunca. El
  59 % de los resultados bilineales de R8 y el 78 % de los trilineales cambian de uno a otro.
- **La RTX, modelada bit a bit:** los pesos son enteros que siempre suman 256, repartidos primero entre
  niveles, luego entre columnas y al final entre filas. Los UNORM se suman con 16 bits; los
  flotantes, alineados al mayor exponente de cada nivel con 4 bits de más, y los empates van arriba.
- **sRGB:** la RTX usa una tabla con 8 bits de mantisa que se aparta hasta 0,43 códigos de la fórmula;
  WARP, 0,000. Si interviene algún texel de 0,125 o más, la suma no conserva nada por debajo de 2^-18. Se
  comprobó aparte con otras 12 texturas, casi todas oscuras: 15,7 millones de muestras, todas idénticas.

<details>
<summary><b>Qué da PASS y cómo se comprueba</b></summary>

**Qué da PASS:** no pasar de 4/256 en ninguna combinación, un margen propio. Las 15 combinaciones de
formato y filtro pasan en la RTX y en WARP: 100 ejecuciones iguales en la GPU y 3 en WARP, con 0
errores y 0 avisos de la capa de depuración. Al elegir un solo nivel no cuentan las muestras a menos
de 1/256 del empate, donde WARP y la RTX toman niveles distintos.

De 17 errores a propósito (14 en la referencia y 3 en el shader), los 17 dan FAIL en los dos
adaptadores. Otros 25 en el modelo de la RTX, como cambiar un redondeo o un bit, bajan todos del 100 %.

</details>

> [!NOTE]
> Solo texturas cuadradas de lado potencia de dos, valores positivos, un canal y LOD explícito. No se
> han mirado las texturas BC con niveles ni cómo filtra AMD. El modelo es empírico, de esta RTX.

### LOD y anisótropo

`--lod` usa una textura en la que cada nivel vale su número, así que lo que devuelve
es el LOD elegido. Con 262 144 derivadas al azar por fila lo compara con la especificación de D3D11, que
admite aproximaciones. Error en niveles:

| Anisotropía máxima | RTX: máx. / medio | RTX frente a su modelo: máx. | RTX: a 4/256 o menos del modelo | WARP: máx. / medio |
|---|---|---|---|---|
| 1 (trilineal) | 0,534 / 0,055 | 0,008 | 100 % | 0,003 / 0,001 |
| 2 | 0,659 / 0,100 | 0,068 | 99,99 % | 0,003 / 0,001 |
| 4 | 0,710 / 0,117 | 0,079 | 99,61 % | 0,003 / 0,001 |
| 8 | 0,738 / 0,125 | 0,094 | 99,98 % | 0,003 / 0,001 |
| 16 | 0,744 / 0,120 | 0,094 | 99,97 % | 0,003 / 0,001 |

- **La RTX se aparta hasta 0,74 niveles; WARP, nada apreciable.** La RTX estima la longitud como el lado
  mayor más 11/32 del menor, y mira también las diagonales (por 11/16).
- **Con anisótropo, además, estrecha la mezcla entre niveles:** la pendiente es 1,5 con anisotropía 2, 1,75
  con 4 y 2 con 8 o 16. Con 8 o 16, la mitad de los LOD usan un solo nivel. Es el comportamiento de la
  «optimización trilineal» del driver de NVIDIA, que seguramente se puede desactivar en su panel.
- **Derivadas automáticas:** `Sample` en compute da exactamente lo mismo que `SampleGrad` en los dos.
- **La huella de la RTX es una caja:** tomas a un texel de distancia, tantas como el ancho redondeado a
  par, y las dos de los extremos con el peso que falte (error de 0,002 como mucho). WARP toma siempre el
  máximo de muestras en una huella algo más estrecha, y difiere de la caja hasta en 0,056.

<details>
<summary><b>Qué da PASS y cómo se comprueba</b></summary>

**Qué da PASS:** no pasar de 1 nivel frente a la especificación, derivadas automáticas iguales y pesos que
sumen 1 dentro de la huella; los márgenes son propios. Pasan los dos: 100 ejecuciones iguales en la GPU
y 3 en WARP, con 0 errores y 0 avisos de la capa de depuración. Los 14 errores a propósito (10 en la
referencia y 4 en el shader) dan FAIL en los dos, y otros 9 en el modelo de la RTX empeoran el parecido.

</details>

> [!NOTE]
> El modelo es empírico, de esta RTX con los ajustes actuales de su driver. La huella solo se ha mirado en
> horizontal y en el nivel 0, y las derivadas automáticas, en compute y no en píxeles. No se sabe qué hace
> AMD.

### Coste de imitar a otra GPU

Si hace falta el BC1 de AMD bit a bit, el hardware de la RTX no sirve.
`--emulate` mide las salidas: decodificar y filtrar en el shader, decodificar al cargar a RGBA8, que
ocupa 8 veces más, o pasarlo a BC7, que ocupa el doble. Son 1024 x 1024 hilos con 16 muestras bilineales cada uno, de una textura BC1, con
coordenadas seguidas o al azar. Milisegundos, p50 de tres ejecuciones en la RTX:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/imitate-dark.svg">
  <img alt="Coste de imitar el BC1 de otra GPU: en el shader pasa de 0,044–0,049 a 0,286–0,287 ms con coordenadas seguidas; decodificar a RGBA8 llega a 4,71–4,93 ms al azar" src="assets/imitate-light.svg" width="880">
</picture>

<details>
<summary><b>Tabla con todas las cifras</b></summary>

| Variante | Iguales a la CPU, RTX | Iguales a la CPU, WARP | 2048², seguidas | 2048², al azar | 8192², seguidas | 8192², al azar |
|---|---|---|---|---|---|---|
| Solo coordenadas | — | — | 0,015–0,018 | 0,036–0,041 | 0,016 | 0,036 |
| Hardware, BC1 | 100 % | 21–26 % | 0,044–0,049 | 0,444–0,481 | 0,044–0,045 | 0,462 |
| Hardware, RGBA8 con el BC1 de AMD | 100 % | 22–27 % | 0,046 | 0,587–0,589 | 0,046 | **4,71–4,93** |
| Hardware, BC1 pasado a BC7 (aproximado) | 100 % | 26–34 % | 0,045 | 0,494–0,498 | 0,045 | 1,96–2,12 |
| Filtro en el shader | 100 % | 67 % | 0,121–0,122 | 0,457–0,530 | 0,120–0,121 | 0,468–0,556 |
| BC1 y filtro en el shader, NVIDIA (sin optimizar) | 100 % | **100 %** | 0,376–0,378 | 0,453–0,543 | 0,374–0,377 | 0,469–0,565 |
| BC1 y filtro en el shader, AMD | 100 % | **100 %** | 0,286–0,287 | 0,549–0,552 | 0,284–0,286 | 0,566–0,571 |
| Igual, con bloques preparados (el doble de memoria) | 100 % | **100 %** | 0,204 | 0,600–0,607 | 0,203–0,206 | 2,05–2,13 |

</details>

- **Se puede imitar exacto:** el shader da lo mismo que la CPU en los dos adaptadores, y con la fórmula
  de NVIDIA, lo mismo que el hardware de la RTX. En WARP el hardware no, porque filtra de otra forma.
- **Con coordenadas seguidas cuesta x5,8–6,5:** 1000 millones de muestras pasan de 2,6–2,9 ms a 17 ms.
  Filtrar en el shader sin decodificar, x2,5–2,8.
- **Cómo se ha optimizado:** la primera versión tardaba 0,387 ms (x7,9–8,8). Empaquetar los canales de dos
  en dos y mirar los pesos en una tabla la baja un 26 %. No ayudan `Gather` ni las ramas para cuando los
  cuatro texeles caen en un bloque. Guardar los extremos ya en 8 bits la deja en x4,1–4,7, con el doble
  de memoria.
- **Al azar manda la memoria:** imitarlo cuesta como mucho x1,3. Decodificar a RGBA8 sale gratis si la
  textura cabe en la caché de la GPU; si no cabe (8192², 256 MB), x10–11. Los bloques preparados de esa
  textura (64 MB) tampoco caben, y cuestan x4,4–4,6.
- **Pasar BC1 a BC7 al cargar:** con índices de 2 bits, BC7 usa los mismos pesos que la fórmula de AMD y
  el hardware lo decodifica exacto. Cuesta lo mismo que el BC1 normal con coordenadas seguidas y ocupa
  el doble; al azar en 8192², que así son 64 MB, x4,3–4,7. No es exacto, pero se acerca mucho en los
  bloques de 4 colores:

| Bloques (al azar) | Cuántos | BC1 en hardware: texeles distintos de AMD | > 1 paso | máx. | BC7: distintos | > 1 paso | máx. | Bloques exactos |
|---|---|---|---|---|---|---|---|---|
| 4 colores | 128 813 | 46,2 % | 20,3 % | 4 | 36,1 % | **0 %** | **1** | 20,6 % |
| 3 colores | 1348 | 21,0 % | 0 % | 1 | 56,3 % | 2,1 % | 8 | 3,4 % |
| 3 colores y transparencia | 131 983 | 15,4 % | 0 % | 1 | 93,2 % | 50,2 % | 255 | 0 % |

- **Cuándo sirve:** para texturas opacas con todos los bloques de 4 colores. Los de 3 colores ya salen a
  1 paso como mucho en la RTX, y en BC7 empeoran: no hay peso 1/2 ni un color negro transparente aparte.
- **Un detalle del filtro:** en texturas de más de 4096, la RTX trunca la coordenada a 1/256 de texel
  en vez de redondearla (comprobado a mano hasta 16384).

<details>
<summary><b>Cómo se comprueba</b></summary>

De 25 errores a propósito en el shader, los 25 dan FAIL en los dos adaptadores. Diez ejecuciones en la
GPU y tres en WARP dan los mismos resultados, con 0 errores y 0 avisos de la capa de depuración. El paso a BC7 da PASS si en
los bloques de 4 colores no pasa de 1 paso y al menos uno de cada cinco sale exacto. De 17 errores a
propósito en él, se detectan 15; los otros dos no cambian nada en esos bloques.

</details>

> [!NOTE]
> Solo hay BC1 bilineal, con el filtro de la RTX, porque el de AMD no es público. Las medidas al azar
> varían entre ejecuciones y no se mide el paso de decodificar, preparar o pasar a BC7 al cargar. Al medir había otras
> aplicaciones usando la gráfica.

## Las tres juntas

`--frame` mete en un mismo fotograma ondas con divergencia (150 dispatches), muestreo bilineal de BC1
(55, con coordenadas seguidas) y 48 MB de texturas nuevas que otro shader lee. Sin imitar nada, las
ondas y el muestreo tardan parecido, unos 2,5 ms. Milisegundos de GPU en la RTX, seis ejecuciones de 400
fotogramas con otras aplicaciones usando la gráfica; «suma» es el fotograma sin imitar más lo que añade cada parte por separado:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/frame-dark.svg">
  <img alt="Milisegundos de GPU en un fotograma: 5,29–5,52 sin imitar nada, 11,46–12,30 con las ondas emuladas, 19,10–20,01 con las texturas en el shader y 25,44–26,34 con las dos cosas" src="assets/frame-light.svg" width="880">
</picture>

<details>
<summary><b>Tabla con todas las cifras</b></summary>

| Ondas (H1) | Muestreo (H3) | Streaming (H2) | p50 | p99 | Suma |
|---|---|---|---|---|---|
| físicas | hardware | nada | 5,21–5,52 | 5,9–6,9 | — |
| emuladas | hardware | nada | 11,39–12,10 | 12,3–13,4 | — |
| físicas | en el shader | nada | 18,87–19,87 | 20,4–21,4 | — |
| emuladas | en el shader | nada | 25,16–26,53 | 26,8–29,4 | 24,9–26,5 |
| físicas | hardware | cola directa | 7,26–7,97 | 8,2–9,4 | — |
| emuladas | hardware | cola directa | 13,62–14,69 | 14,8–15,9 | 13,5–14,7 |
| físicas | en el shader | cola directa | 21,19–21,88 | 23,0–24,1 | 21,2–22,2 |
| emuladas | en el shader | cola directa | 27,25–28,63 | 28,4–30,4 | 27,4–29,0 |
| físicas | hardware | cola de copia | 5,29–5,52 | 6,3–7,4 | — |
| emuladas | hardware | cola de copia | 11,46–12,30 | 12,6–14,7 | 11,3–12,3 |
| físicas | en el shader | cola de copia | 19,10–20,01 | 20,6–21,9 | 18,8–19,9 |
| emuladas | en el shader | cola de copia | 25,44–26,34 | 26,6–28,2 | 24,8–26,7 |

</details>

- **Los costes se suman:** con la gráfica libre y el shader sin optimizar, el total no se apartaba más
  de un 1,2 % de la suma de las partes. En estas seis, con ruido, hasta un 8,3 %, sin tendencia clara.
- **A igual trabajo de partida, pesan las texturas imitadas:** añaden 13,5–14,6 ms (19,6 sin
  optimizar), las ondas 6,0–6,8 y subir 48 MB, 1,9–2,7 por la cola directa y casi nada por la de copia.
- **Pero no siempre hacen falta:** las ondas emuladas son necesarias para que el resultado sea correcto.
  Imitar texturas solo lo es para igualar bit a bit BC1 a BC5; BC6H y BC7 ya salen exactas.
- **Por cada milisegundo afectado:** las ondas de esta prueba pasan a 3,6 ms (de 1,2 a 8,8 en otras
  variantes) y el muestreo imitado a unos 6, aunque con coordenadas al azar casi no cambia. El streaming
  depende de los MB, no del fotograma.
- **Conclusión por ahora:** con streaming por la cola de copia y las texturas del hardware, lo que más
  pesa es H1. Desde disco manda H2 al pasar de 48 MB por fotograma, y si se exige igualdad bit a bit
  en BC1 a BC5, manda H3.

<details>
<summary><b>Cómo se comprueba</b></summary>

Cada combinación comprueba los tres resultados: las teselas que vio el shader, lo que escribieron las
ondas y lo que salió del muestreo. Las 12 pasan en las seis ejecuciones y en otra con la capa de
depuración (0 errores y 0 avisos). De siete errores a propósito, los siete dan FAIL.

</details>

> [!NOTE]
> Qué parte de un fotograma real hay de cada cosa no se sabe: es sintético y solo de cómputo. Las ondas
> son un caso intermedio (divergencia en grupos de 64) y el streaming sale de memoria, no de disco. No se ha ejecutado en WARP.

## Conformidad de imagen

### Rasterizado

`--raster` dibuja triángulos sin render target: el pixel shader apunta en un búfer qué
triángulo le ha llegado, sus muestras cubiertas, los valores interpolados y las derivadas. La CPU repite
las cuentas con enteros. Son 8 imágenes de 1024 x 1024 por fila (2 en el recorte), unos 10 segundos:

| Caso | Píxeles dibujados | Mal, RTX | Mal, WARP | Error máx. al interpolar, RTX | WARP |
|---|---|---|---|---|---|
| Triángulos al azar | 645 335 | **0** | **0** | 2,1e-5 | 2,0e-3 |
| Malla de 8192 triángulos | 8 388 608 | **0** | **0** | 1,9e-6 | 9,7e-5 |
| Vértices en 1/1024 de píxel | 645 361 | **0** | **0** | 1,3e-5 | 1,6e-3 |
| Triángulos enormes, de -4096 a 4096 píxeles | 8 388 608 | **0** | 135, todos junto a un borde | — | — |
| Recorte por z y por detrás de la cámara | 2 097 152 | 56, todos junto a un borde | 70, todos junto a un borde | — | — |
| Líneas, sin los extremos | 97 506 columnas | **0** | **0** | — | — |
| 4 muestras por píxel | 782 929 | **0** | **0** | — | — |
| 8 muestras por píxel | 823 285 | **0** | **0** | — | — |

- **Qué píxeles se dibujan es exacto:** regla de arriba-izquierda, vértices a 1/256 de píxel y posiciones
  estándar de las muestras. Aquí no hay nada que imitar, siempre que la otra GPU siga las mismas reglas.
- **El recorte mueve un poco los bordes:** seguramente porque al cortar un triángulo salen vértices nuevos
  que se vuelven a redondear. Todos los píxeles distintos están a 1/32 de píxel o menos de un borde. Con
  triángulos enormes, la RTX sale exacta, como si no recortara, y WARP no.
- **La malla no tiene huecos ni solapes:** cada píxel se dibuja exactamente una vez.
- **Los vértices se redondean al par en los empates** en los dos adaptadores, como la referencia de la
  especificación: 0 píxeles mal, frente a 178 si se redondea hacia arriba y 496 si se trunca.
- **La interpolación no es exacta ni igual:** los valores son aproximados. La RTX se queda en 2e-5 y WARP
  en 2e-3, los dos en triángulos al azar, que incluyen algunos muy finos.

<details>
<summary><b>Qué da PASS y cómo se comprueba</b></summary>

**Qué da PASS:** ni un píxel mal (en los enormes y el recorte, ninguno a más de 1/32 de un borde) y la
interpolación (con y sin perspectiva, z, w y derivadas) a menos de 1/256, márgenes propios. Pasan los dos:
20 ejecuciones iguales en la GPU y 2 en WARP, con 0 errores y 0 avisos de la capa de depuración. De 35
errores a propósito (26 en la referencia o el programa y 9 en los shaders), los 35 dan FAIL en los dos.

</details>

> [!NOTE]
> Ni rasterizado conservador, ni las 16 muestras, ni los extremos de las líneas, ni los planos de recorte
> propios. No se sabe qué hace AMD al interpolar ni si redondea los vértices igual.

### Salida

`--output` escribe colores y profundidades conocidos y compara lo que queda guardado, la mezcla
y la prueba de profundidad, con 262 144 píxeles por fila. La [especificación de D3D11](https://microsoft.github.io/DirectX-Specs/d3d/archive/D3D11_3_FunctionalSpec.htm) admite 0,6
pasos al pasar a enteros (0,5 es el redondeo ideal) y pide truncar al perder precisión en flotantes.
Pasos máximos frente al ideal:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/output-dark.svg">
  <img alt="Error máximo al guardar: la RTX no pasa del límite de 0,6 en ningún formato; WARP lo supera en RGBA8 SRGB (0,843) y D24 (0,750)" src="assets/output-light.svg" width="880">
</picture>

<details>
<summary><b>Tabla con todas las cifras</b></summary>

| Formato | RTX | WARP |
|---|---|---|
| RGBA8 UNORM | 0,562 | 0,500 |
| RGBA8 SRGB | 0,600 | **0,843** |
| RGB10A2 UNORM | 0,562 | 0,500 |
| R16 UNORM | 0,562 | 0,502 |
| R8 SNORM | 0,562 | 0,500 |
| RGBA16 FLOAT y R11G11B10 FLOAT | truncan, 100 % | truncan, 100 % |
| R32 FLOAT y D32 FLOAT | exactos | exactos |
| D16 UNORM | 0,561 | 0,502 |
| D24 UNORM | 0,563 | **0,750** |

</details>

| Mezcla: pasos máximos | RTX: suma, resta y mínimo | RTX: alfa | RTX: alfa premultiplicado | RTX: producto | WARP, todas |
|---|---|---|---|---|---|
| RGBA8 UNORM | 0,56 | 1,34 | 1,44 | 1,05 | 0,50 |
| RGB10A2 UNORM | 0,55 | 1,35 | 1,47 | 1,04 | 0,50 |
| RGBA8 SRGB, en 1/255 lineal | 1,29–3,15 | 3,15 | 3,36 | 3,48 | 1,13–1,15 |
| RGBA16 FLOAT, del mayor operando | 0,97–1,47 | 2,25 | 1,73 | 1,45 | 0,97–1,00 |

| Resolver MSAA: pasos máximos | RTX, 4 muestras | RTX, 8 muestras | WARP, 4 | WARP, 8 |
|---|---|---|---|---|
| RGBA8 UNORM | 0,50 | 0,50 | 0,50 | 0,50 |
| RGBA8 SRGB | 1,77 | 1,40 | 0,76 | 0,58 |
| RGBA16 FLOAT, de 1/1024 | 0,25 | 0,25 | 0,25 | 0,38 |

| Una capa negra sobre un 188, las dos en RGBA8 SRGB | El 188 leído, RTX | WARP | Alfa 0 | Alfa 128 | Alfa 255 |
|---|---|---|---|---|---|
| Leer UNORM, guardar UNORM | 0,737 | 0,737 | 188 | 94 | 0 |
| Leer sRGB, guardar UNORM | 0,504 | 0,503 | **128** | **64** | 0 |
| Leer sRGB, guardar sRGB | 0,504 | 0,503 | 188 | **137** | 0 |
| Leer sRGB, codificar en el shader, guardar UNORM | 0,504 | 0,503 | 188 | 94 | 0 |

- **Resolver MSAA es la media redondeada:** en RGBA8, exacta salvo hacia qué lado caen los empates. En sRGB se
  promedia en lineal en los dos, y la RTX se aparta hasta 1,77 pasos.
- **La RTX cumple la especificación en todo, apurando el margen:** redondea 1/16 de paso antes o después de lo
  ideal. Así que el 2,8 % de los valores de una rampa en RGBA8 no salen iguales a los de WARP.
- **La mezcla se nota más:** con alfa en RGBA8, el 84,1 % de los resultados de la RTX son los ideales, y
  en sRGB el 80,9 %. La especificación solo pide calcular con la precisión del formato o más.
- **Importa más dónde se mezcla que cómo redondea:** estas cuatro formas de componer dos
  planos dejan 64, 94 o 137, igual en los dos. La primera y la última acaban igual: solo las separa lo que se lee.
  Ninguna dice cuál usa otro sistema.
- **Leer una textura sRGB como UNORM es válido aquí:** los dos adaptadores admiten `CastingFullyTypedFormatSupported`
  y la capa de depuración no protesta. Sí lo hace con una vista de otra familia, como R32 FLOAT.
- **WARP no cumple en cuatro filas:** las dos de sRGB, D24 y los NaN en SNORM, que no pasan a 0.
- **La prueba de profundidad es exacta en los dos** con los valores ya convertidos: 0 píxeles mal con `<`,
  `<=`, `=` y `>`, aunque la segunda pasada se aparte poquísimo de la primera.

<details>
<summary><b>Cómo lo hace la RTX, bit a bit</b></summary>

El programa compara cada resultado con un modelo ajustado a lo que
devuelve. Coincide en el 100 % de los píxeles en las 16 filas de formatos, las 24 de mezcla, las 4
de composición y las 3 de profundidad:

- **A enteros:** trunca el valor a 4 bits más que el formato y de ahí va al más cercano, con los empates hacia
  abajo. El alfa de 2 bits sale del código de 10, y en sRGB usa una tabla de 255 umbrales.
- **D24:** lo exacto sería `z·2^24 - z`, redondeado. Hasta 0,5, la `z` que se resta va truncada a 4 bits.
- **Mezcla en enteros:** primero convierte el color y el alfa al formato, y luego mezcla con enteros
  redondeando. Por eso con alfa se aparta hasta 1,35 pasos.
- **Mezcla en sRGB:** codifica el color a 8 bits, lo vuelve a leer con su tabla, mezcla con flotantes de 16 bits
  y codifica el resultado.
- **Mezcla en RGBA16 FLOAT:** trunca el color y el alfa a 16 bits, y redondea 1 - alfa al más cercano. Cada
  producto se trunca a 2 bits más que el mayor, con una marca si ha perdido algo, y la suma va al par.

Las dos tablas de sRGB se miden en el propio adaptador al empezar. WARP no se parece a este modelo: por
ejemplo, con alfa en RGBA8 coincide en el 84 %.

</details>

<details>
<summary><b>Qué da PASS y cómo se comprueba</b></summary>

**Qué da PASS:** 0,6 pasos en los formatos enteros, truncar en los flotantes, los NaN donde tocan, la
profundidad exacta, la mezcla a menos de 4 pasos y resolver MSAA a menos de 2, estos dos márgenes propios. En la composición, leer a
menos de 1 código y los tres píxeles conocidos a 1 como mucho. La RTX pasa las 53 filas y
WARP, 49. Son 50 ejecuciones iguales en la GPU y 2 en WARP, con 0 errores y 0 avisos de la capa de
depuración. De 50 errores a propósito se detectan 49; el otro solo cambia una columna informativa. De
otros 38 en el modelo de la RTX, 37 bajan del 100 % en alguna fila; el otro da siempre lo mismo.

</details>

> [!NOTE]
> No se miran el estarcido, el ditherizado, la mezcla con varias salidas ni lógica. No se sabe
> cómo redondea AMD. El modelo es empírico, de esta RTX, y solo con las seis mezclas de la tabla.

### Caché de pipelines

`--cache DIR` guarda un pipeline en un proceso y lo carga en otro, que antes crea otros samplers fijos. La textura
distingue los tres samplers de su firma raíz: sin filtrar debe dar 0, lineal 0,25 y trilineal 1,1875. Cada lectura
es un proceso aparte, con un pipeline que el driver no ha visto nunca: de gráficos, de cómputo, de malla y, con un
shader de 78 KB, otra vez de gráficos y de cómputo. Tarda algo más de tres minutos, con archivos temporales pequeños
en DIR. En la RTX, con el driver 32.0.16.2124, si al guardar no se creó nada antes:

| El proceso que carga crea | Gráficos | Cómputo, al cargar | Cómputo, 1 s después |
|---|---|---|---|
| nada más | bien | bien | bien |
| otros 10 samplers, antes | **3,0625 4 4** | **3,0625 4 4** | bien |
| los tres suyos al revés, antes | **1,1875 0,25 0** | **1,1875 0,25 0** | bien |
| otros 10 samplers, después de los suyos | bien | bien | bien |
| otros 10 samplers, liberados antes de los suyos | bien | bien | bien |

- **El driver acepta el pipeline y lee con otros samplers,** sin ningún error, desde `CachedPSO` y desde
  `ID3D12PipelineLibrary`. Compilado en frío sale siempre bien. Lo encontraron otros en [XCL](https://github.com/xcl-dev/xcl/issues/3044).
  Malla y los shaders grandes dan lo mismo en las filas que se prueban con ellos.
- **Las 119 lecturas malas de 336 son todas las que predice su modelo:** la caché guarda el puesto de cada sampler en una
  tabla del proceso, por orden de creación. Un puesto soltado conserva lo que tenía: se da al mismo sampler si vuelve
  y, si no, al primero que llegue. Esto último no estaba en el modelo, que fallaba en una fila nueva.
- **En cómputo se arregla solo, sin cambiar de pipeline,** y en gráficos y malla no: siguen mal a los 20 s. Seguramente
  el driver usa lo guardado mientras prepara el bueno. Cuánto tarda depende del tamaño: el shader grande, que en frío
  se compila en 0,3 s, seguía mal a los 0,2 s de cargarlo y bien a los 3 s.
- **Una prueba puede no verlo:** si lee en cuanto carga, un segundo proceso acierta con un shader de 5 KB o menos y falla con
  uno de 40 KB o más, también tras compilarlo en frío. Entre medias sale de una forma u otra.
- **WARP acierta las 336.**

Lo arregla un preludio, también en cómputo y nada más cargar: una firma raíz con los samplers del programa y otros,
que todos los procesos crean antes que nada, en el mismo orden. También es [idea de otros](https://github.com/xcl-dev/xcl/issues/505).
Si el proceso que guarda lo creó:

| El proceso que carga crea | Al cargar |
|---|---|
| el mismo preludio | bien |
| el mismo preludio y, después, otros 10 samplers | bien |
| un sampler nuevo y, después, el preludio | **4 0 0,25** |
| los samplers del preludio en otro orden | **4 4 4** |
| nada | **0 0 0** |

En malla, además, la descripción tiene que llevar la topología (`PRIMITIVE_TOPOLOGY`). Sin ella, el runtime no acepta
lo guardado, tampoco en WARP: da `E_INVALIDARG`.

<details>
<summary><b>Qué da PASS y cómo se comprueba</b></summary>

**Qué da PASS:** todas las lecturas con sus samplers, o que el driver rechace lo guardado. WARP pasa y la RTX no:
31 de 56 filas dan FAIL. La RTX da lo mismo, celda a celda, en 5 ejecuciones, y WARP en 2. Con otra
copia del programa a la vez cambian unas pocas lecturas de cómputo. Hay 0 errores y 0 avisos de la capa de depuración. Se detectan
los 31 errores a propósito en el programa, el modelo y los shaders. Debajo de cada tabla, el programa da la mediana de lo que
tarda en crear o cargar el pipeline: en cómputo, 18 a 24 ms en frío, 1,3 a 1,7 en la primera carga y 0,5 en la segunda; con
el shader grande, unos 300, 21 a 23 y 1.

</details>

> [!NOTE]
> Una gráfica y un driver: de otros solo se sabe lo que cuentan otros. Los tiempos de espera y los tamaños salen de una
> medida aparte, con 1 a 5 repeticiones. Que el driver prepare el bueno por detrás se deduce de ellos.

## Qué demuestra un PASS

Que, en ese adaptador y con ese driver, D3D12 reproduce **bit a bit** la
semántica de una suma prefija exclusiva de 64 hilos lógicos con enteros. Lo
hace solo con `SV_GroupIndex`, `groupshared` y barreras de grupo, sin depender
del ancho ni del orden de las lanes físicas.

La prueba de divergencia añade que `WavePrefixSum`, `WavePrefixCountBits` y
`WaveActiveCountBits` se reproducen bit a bit dentro de un `if`/`else` y de un
bucle con salida temprana, también con otro bucle divergente anidado, para 8
patrones de lanes activas y grupos de 64 y de 256 hilos.

La de tres niveles añade un `return` en el bucle más interno. Tras él, la onda física no
está definida igual en todas partes: la RTX 4070 SUPER vuelve a juntar las lanes después
del `if`/`else`, y la referencia coincide con ella (0 discrepancias); WARP no, y difiere
en 376 085 valores, todos en el recuento final. La traducción pasa en ambos porque
supone que se juntan; no se sabe qué hace el hardware original.

La prueba de floats demuestra que la traducción es determinista: suma siempre en
el mismo árbol, que la CPU reproduce bit a bit, y el mínimo, el máximo y el punto
fijo son exactos. **No** demuestra que iguale bit a bit la suma de floats de una
consola: HLSL no fija el orden de `WavePrefixSum` y el de AMD no es público.

| Dato medido con redondeo (grupos impares) | RTX 4070 SUPER | WARP |
|---|---|---|
| Suma emulada igual a la secuencial | 174 591 de 524 288 (33 %) | igual |
| `WavePrefixSum` física igual a la secuencial | 235 886 de 524 288 (45 %) | 524 288 (100 %) |
| Peor error de la suma emulada / cota teórica | 0,49 | 0,49 |

Con datos cuyas sumas parciales son exactas (grupos pares), todo coincide bit a bit.

Con divergencia, el orden de suma también cambia el flujo: 35 084 de 524 288 lanes
con redondeo dan otro número de vueltas si se suma en árbol en vez de en secuencia.
La emulada iguala a la secuencial en 195 985 (37 %), y la física de la RTX 4070
SUPER a su propia referencia secuencial en 249 371 (48 %; WARP, 100 %).
Con bucles anidados son 36 889 lanes, 167 689 (32 %) y 218 309 (42 %; WARP, 100 %).

La de casos especiales cubre NaN, infinitos, ceros con signo y denormales, también en
`float16_t`. HLSL deja abiertos varios puntos, así que se midió qué hace la onda física:

| Caso | RTX 4070 SUPER | WARP | La traducción |
|---|---|---|---|
| NaN en `WaveActiveMin`/`Max`, `float` | los ignora (100 %) | los ignora (100 %) | los ignora |
| NaN en `WaveActiveMin`/`Max`, `float16_t` | **no**: 96–97 %, y distinto en cada lane | los ignora (100 %) | los ignora |
| Denormales a cero: ¿también en mínimo y máximo? | sí (100 %) | sí | sí |
| Signo del mínimo entre +0 y −0, `float` | −0 (100 %) | según el orden (56 %) | −0 |
| Todas las lanes activas son NaN y la onda está incompleta | ±FLT_MAX | ±infinito | NaN |
| Precisión real de `min16float` | 16 bits (365 804 de 365 804) | 16 bits (igual) | no aplica |

Una primera versión no ponía a cero los denormales en el mínimo y daba PASS, porque la
referencia tenía el mismo error; lo reveló la comparación con la onda física.

**Por qué falla `float16_t` en la RTX 4070 SUPER.** Se comporta como una reducción en
mariposa: cada lane se combina con su pareja a distancia 16, 8, 4, 2 y 1, quedándose con
`a < b ? a : b`. Con un NaN esa comparación es falsa, así que el NaN salta a la pareja en
cada paso, acaba en la lane espejo (31 − n) y por el camino borra mínimos parciales. Por eso
`WaveActiveMin` da resultados distintos en lanes de la misma onda. Este modelo reproduce los
1 048 576 valores del mínimo y los del máximo, también el signo de los ceros. Es una
inferencia a partir de los resultados: el código del driver no es público. Con `float` no
ocurre.

Con divergencia se añade que los NaN e infinitos de las lanes inactivas no se cuelen, y que
una comparación con NaN no saque a la lane del bucle. La fila de ±FLT_MAX e infinito se
midió ahí: con la onda completa ambos dan NaN, pero si falta alguna lane aflora el valor
neutro interno, que es distinto en cada adaptador. No hay una semántica común que imitar.

Los bucles anidados repiten lo mismo con dos niveles. La primera versión daba PASS pero no
detectaba que una lane con NaN saliera antes del bucle interno: si su `acc` es NaN, también
lo es el de todas las posteriores y no se nota. Se reforzó para que el bucle interno use
`WaveActiveMin` de las lanes que siguen dentro, y ahora se detecta.

> [!WARNING]
> **Qué no cubre.** No cubre más de tres niveles de bucle
> ni la equivalencia con una consola real. Se supone que la onda lógica es
> `SV_GroupIndex / 64` y la lane `SV_GroupIndex % 64`; HLSL no garantiza que el
> hardware original reparta así los hilos.

## Detalles

<details>
<summary><b>Pruebas y shaders</b></summary>

| Ruta | Shader | Para qué sirve | ¿Decide el resultado? |
|---|---|---|---|
| 1. Física | `prefix_wave_default.cso` (cs_6_0) | `WavePrefixSum` con la onda que elija el driver. Registra `WaveGetLaneCount`, `WaveGetLaneIndex` y un id de onda para ver dónde reinicia la suma. | No (diagnóstico) |
| 2. Lógica de 64 | `prefix_logical64.cso` (cs_6_0) | Escaneo sobre `SV_GroupIndex` con `groupshared` y barreras en flujo uniforme. No usa intrinsics de onda. | **Sí**: PASS/FAIL y código de salida |
| 2b. Lógica de 64, grupos de 256 | `prefix_logical256.cso` (cs_6_0, `-D GROUP_SIZE=256`) | La misma suma con 4 ondas lógicas por grupo. | **Sí** |
| 3. Nativa | `prefix_wave_native64.cso` (cs_6_6) | `[WaveSize(64)]`, solo si el adaptador declara 64 en `[WaveLaneCountMin, WaveLaneCountMax]` y SM 6.6. | No (se informa aparte) |
| Divergencia | `divergence_logical64.cso` (cs_6_0) | Suma y ballot de 64 lanes dentro de un `if`/`else` y un bucle divergentes, traducidos con predicados. | **Sí** |
| Divergencia 256 | `divergence_logical256.cso` (cs_6_0, `-D GROUP_SIZE=256`) | Lo mismo con 4 ondas lógicas por grupo, cada una con otro patrón de lanes y otro número de iteraciones. | **Sí** |
| Bucles anidados | `nested_logical64.cso` y `nested_logical256.cso` (`-D NESTED=1`) | Un bucle divergente dentro de otro, cada uno con su votación y su salida temprana. `nested_wave.cso` es su versión física. | **Sí** |
| Tres niveles con `return` | `deep_logical64.cso` y `deep_logical256.cso` (`-D DEEP=1`) | Tres bucles divergentes; el más interno hace `return` y la lane deja de contar en todo lo posterior. `deep_wave.cso` es la versión física. | **Sí** |
| Divergencia física | `divergence_wave.cso` (cs_6_0, `-D PHYSICAL=1`) | El programa original con la onda del driver. Valida la referencia de CPU contra hardware. | No (diagnóstico) |
| Floats | `float_logical64.cso` y `float_logical256.cso` (cs_6_0) | Suma exclusiva, mínimo y máximo de floats, y la suma en punto fijo. `float_wave.cso` es `WavePrefixSum` física. | **Sí** |
| Floats con divergencia | `float_divergence_logical64.cso` y `float_divergence_logical256.cso` | Sumas y mínimos de floats dentro de ramas y de un bucle cuya salida depende de los últimos bits. `float_divergence_wave.cso` es la versión física. | **Sí** |
| Casos especiales | `special_preserve_*`, `special_ftz_*` y `half_*` (cs_6_2); con divergencia, `*_div_*` (`-D DIVERGENT=1`); en bucles anidados, `*_nested_*` (además `-D NESTED=1`) | NaN, infinitos, ±0 y denormales, con `-denorm preserve`, `-denorm ftz` y `float16_t`. Las versiones `_wave` son las físicas; `min16_logical64.cso` mide la precisión de `min16float`. | **Sí** |
| Floats en bucles anidados | `float_nested_logical64.cso` y `float_nested_logical256.cso` (`-D NESTED=1`) | Un bucle de floats dentro de otro; las vueltas y la salida del interno dependen de los bits del resultado. `float_nested_wave.cso` es la versión física. | **Sí** |

Datos de entrada (16 384 grupos de 64; la tabla de salida muestra los dos primeros):

- **Caso 0:** 64 valores iguales a 1. La CPU debe dar `e[31]=31`, `e[32]=32`, `e[63]=63`; el programa lo comprueba antes de usar la GPU.
- **Caso 1 y resto de grupos:** enteros 0..15 generados con un LCG de semilla fija `0x5EED1234`. Es un LCG explícito, no `std::uniform_int_distribution`, para que la secuencia sea la misma con cualquier compilador.

La ruta física se valida sin suponer ningún orden de lanes. La CPU agrupa los
hilos por `(grupo, WaveReadLaneFirst(SV_GroupIndex))`, los ordena por lane
física y recalcula la suma en ese orden.

</details>

<details>
<summary><b>Sensibilidad: ¿detecta barreras que faltan?</b></summary>

`tests/controls.py` rompe los shaders de 594 formas y comprueba que la prueba da FAIL.
Tarda unos 25 minutos con 10 ejecuciones por control, y necesita Python y `build.bat`:

```powershell
python tests/controls.py                                 # todos
python tests/controls.py --reps 1                        # rápido, un par de minutos
python tests/controls.py --only "float_" --adapter 1     # un subconjunto, en WARP
```

Devuelve 0 si no hay ningún control sin detectar, 1 si lo hay o falla un shader original,
y 2 si algo no se puede ejecutar. En WARP devuelve 1: no detecta 140 de los 594.

**Resultado en la RTX 4070 SUPER:** los 594 se detectan. 590 fallaron en todas las
ejecuciones. Los otros cuatro son la misma carrera, quitar «any: tras limpiar» en floats
con grupos de 256, y aparecen a veces: 90 de 100 en `float_divergence_logical256`, 72 de
100 en `half_div_logical256`, y 8 y 5 de 10 en `special_preserve_div_logical256` y
`special_ftz_div_logical256`. Con `--reps 1` pueden salir como MAL.

El resto de la sección resume las medidas hechas a mano antes de automatizarlas.

Medido en una RTX 4070 SUPER y en WARP (`--adapter 1`) quitando barreras de
`prefix_logical64.hlsl`. Con solo 2 grupos y la entrada en el heap UPLOAD, la
GPU pasaba 93 de 100 veces sin ninguna barrera.

| Shader | GPU: FAIL | WARP: FAIL |
|---|---|---|
| Original (13 barreras) | 0/100 | 0/5 |
| Sin ninguna barrera | 100/100 | 5/5 |
| Sin la barrera inicial | 100/100 | 0/5 |
| Sin la barrera tras leer | 100/100 | 5/5 |
| Sin la barrera tras escribir | 100/100 | 0/5 |
| Sin el último paso (offset 32) | 100/100 | 5/5 |

WARP no detecta todos los casos, así que su PASS por sí solo no basta.

En `divergence.hlsl` la GPU da FAIL 20/20 (y 0/100 sin modificar) con cada uno
de estos cambios: quitar cualquiera de las 6 barreras del código, no predicar las
sumas de la rama, contar lanes inactivas en la votación, no sumar la mitad baja
del ballot y omitir la salida temprana. WARP solo detecta 6 de los 10.

Con grupos de 256 se detectan los mismos diez y otros tres: mezclar ondas en el
ballot, mezclarlas en la suma y votar solo con la primera onda (WARP: 9 de 13).
Salir del bucle por onda individual, que es comportamiento indefinido porque deja
hilos sin llegar a las barreras, solo se probó en WARP y **allí pasa**: la prueba
no lo detecta. No se ejecutó en la GPU por riesgo de cuelgue.

Con bucles anidados se añaden cuatro cambios: que el bucle interno ignore la
máscara del externo, contar lanes inactivas en su votación, omitir su salida
temprana y omitir el conteo posterior. La GPU da FAIL 20/20 en los 14 de grupos de
64 y en los 17 de grupos de 256. WARP detecta 10 de 14 y 13 de 17.

En `floats.hlsl` la GPU da FAIL 20/20 con ocho cambios: quitar cualquiera de las
4 barreras del código, calcular la exclusiva como inclusiva menos propio, omitir el
último paso, comparar los floats como enteros sin corregir el signo y truncar el
punto fijo. Con grupos de 256 se añaden tres (mezclar ondas en la suma, mezclarlas
en el mínimo y que la exclusiva cruce de onda). Tras parametrizar el tamaño de
grupo se repitieron 10 veces: FAIL 10/10 en los 8 y en los 11. WARP: 5/8 y 8/11. Quitar `precise` no cambia el resultado con esta
versión de DXC y del driver.

En `float_divergence.hlsl` la GPU da FAIL 10/10 en 17 cambios con grupos de 64 y en
21 con grupos de 256, uno de ellos intermitente (WARP: 12/17 y 16/21). Quitar la barrera «any: tras leer» no da
FAIL porque es redundante: entre esa lectura y el siguiente borrado de `gsAny` hay
siempre otras barreras. Salir del bucle por onda individual tampoco se probó aquí.

</details>

<details>
<summary><b>Valores de referencia</b></summary>

Calculados en CPU. Las columnas "física" son lo que predice una onda de 32
lanes, no una medición.

| gi | caso 0: entrada | caso 0: CPU | caso 0: física 32 | caso 1: entrada | caso 1: CPU | caso 1: física 32 |
|---|---|---|---|---|---|---|
| 0  | 1 | 0  | 0  | 13 | 0   | 0   |
| 30 | 1 | 30 | 30 | 15 | 243 | 243 |
| 31 | 1 | 31 | 31 | 14 | 258 | 258 |
| 32 | 1 | 32 | **0** | 7 | 272 | **0** |
| 33 | 1 | 33 | 1  | 14 | 279 | 7   |
| 62 | 1 | 62 | 30 | 7  | 422 | 150 |
| 63 | 1 | 63 | 31 | 10 | 429 | 157 |

En una GPU con ondas de 32, lo esperable es: ruta física coherente con sus ondas
pero distinta de la suma lógica (reinicia en gi = 32), ruta lógica PASS y
comparación nativa OMITIDA si el rango de onda es [32, 32].

</details>

<details>
<summary><b>Estructura del proyecto</b></summary>

```
wave64-prefix-test/
├── .github/ISSUE_TEMPLATE        formulario para mandar resultados
├── .github/workflows/warp.yml    pruebas automáticas en WARP
├── LICENSE                       MIT
├── CMakeLists.txt
├── build.bat                     compila sin CMake
├── assets/                       gráficos de los README (charts.py los genera)
├── src/main.cpp                  host D3D12 en C++17
├── src/streaming.h               experimentos de H2 (--stream, --disk)
├── src/disk.h                    archivo temporal leído sin la caché de Windows
├── src/bc.h                      texturas BC frente a la CPU (--bc)
├── src/filter.h                  filtrado frente a la CPU (--filter)
├── src/emulate.h                 coste de imitar a otra GPU (--emulate)
├── src/transcode.h               de BC1 a BC7 con los pesos de AMD
├── src/frame.h                   las tres hipótesis juntas (--frame)
├── src/lod.h                     LOD y anisótropo frente a la CPU (--lod)
├── src/raster.h                  rasterizado frente a la CPU (--raster)
├── src/output.h                  salida frente a la CPU (--output)
├── src/cache.h                   pipelines que guardó otro proceso (--cache)
├── tests/controls.py             controles de sensibilidad
└── shaders/
    ├── prefix_logical64.hlsl     ruta 2 (principal): groupshared + barreras
    ├── divergence.hlsl           operaciones de onda dentro de ramas y bucles
    ├── common.hlsli              datos, máscaras y tamaño de grupo compartidos
    ├── floats.hlsl               suma, mínimo y máximo de floats
    ├── float_divergence.hlsl     lo mismo dentro de ramas y bucles
    ├── specials.hlsl             NaN, infinitos, denormales y 16 bits
    ├── stream_read.hlsl          lectura de texturas de H2
    ├── bc_read.hlsl              lectura de texturas BC de H3
    ├── filter.hlsl               filtrado de texturas de H3
    ├── lod.hlsl                  LOD y anisótropo, de H3
    ├── raster.hlsl               vertex y pixel shader de --raster
    ├── output.hlsl               vertex y pixel shader de --output
    ├── cache.hlsl                pixel, compute y mesh shader de --cache
    ├── emulate.hlsl              BC1 y filtro en el shader, de H3
    └── prefix_wave.hlsl          ruta 1 (WavePrefixSum físico) y
                                  ruta 3 ([WaveSize(64)] con -D NATIVE_WAVE64=1)
```

</details>
