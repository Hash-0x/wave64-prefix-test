# OpenMW compute ripple simulation

Source: [upstream core/ripples_simulate.comp](https://github.com/OpenMW/openmw/blob/d82ecab60a378581bf0a5494ac67f993894d39f5/files/shaders/core/ripples_simulate.comp)
and the existing [upstream helper](../openmw-ripples/ripples.glsl).
See [GPL-3](../openmw/COPYING). The Vulkan input expands the include only.
Mesa RADV 25.0.7 on null NAVI21 produced the captured GFX1030 instructions.

The lifter decodes workgroup/local coordinate formation, nine native image
loads, floating-point stencil operations, the signed RGBA tuple and one
native image store. The target uses a mip-zero SRV and RGBA16F UAV with no
sampler or raster draw. The fixtures dispatch exact 16×16 multiples; edges
use zero extension (explicit in the software comparison and D3D12 reference).
Nothing here assumes arbitrary shaders follow this capture's descriptor ABI.

```sh
python3 prepare.py ripples.comp capture.c
glslangValidator -V --target-env vulkan1.2 -o ripples.comp.spv ripples.comp
cc -std=c17 -O2 -Wall -Wextra -Werror capture.c -lvulkan -o capture
# Set VK_DRIVER_FILES and if needed LD_LIBRARY_PATH for Mesa RADV 25.0.7.
MESA_SHADER_CACHE_DISABLE=true RADV_FORCE_FAMILY=NAVI21 ./capture ripples.comp.spv
python3 ../extract_radv_words.py compute-0-2.txt captured.bin
cmp captured.bin gfx1030.bin
python3 lift.py gfx1030.bin hlsl lifted.hlsl
dxc -T cs_6_0 -E mainCS -Ges -Fo compute.dxil lifted.hlsl
# Optional OpenGL comparison (requires moderngl and numpy):
LIBGL_ALWAYS_SOFTWARE=1 python3 -B compare.py
```

D3D12 WARP: from the root, run `build.bat --rdna2-probe --hsaco`, then
`build\bin\rdna2_night_textures.exe --openmw-compute openmw-compute`.
The reference and translated paths update distinct ping-pong textures for 12
steps, with seeds on a workgroup seam and next to the viewport edge.
