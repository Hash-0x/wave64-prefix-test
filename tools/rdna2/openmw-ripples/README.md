# OpenMW compatibility ripple simulation, RDNA 2 to DXIL

This fixture uses OpenMW's original [ripple fragment pass](https://github.com/OpenMW/openmw/blob/d82ecab60a378581bf0a5494ac67f993894d39f5/files/shaders/compatibility/ripples_simulate.frag) and [water helpers](https://github.com/OpenMW/openmw/blob/d82ecab60a378581bf0a5494ac67f993894d39f5/files/shaders/lib/water/ripples.glsl). See [upstream GPL-3](../openmw/COPYING). The Vulkan adapter only substitutes the map size (128), expands the include and adapts the legacy GLSL interface. The fixture does not include rain, the full water material, or the game renderer.

The native binary emitted by RADV 25.0.7 on null NAVI21 was translated from little-endian words. The RDNA2 texture instructions include both contiguous and explicit non-sequential vector addresses. The translator maps one image and a linear clamp sampler (t0/s0) and preserves signed RGBA half exports. The test runs two independent ping-pong trajectories: each reference or lifted pass consumes its own output from the previous step.

```sh
python3 prepare.py probe.frag
glslangValidator -V --target-env vulkan1.2 -o probe.vert.spv ../stk/capture.vert
glslangValidator -V --target-env vulkan1.2 -o probe.frag.spv probe.frag
patch -o capture.c ../capture_vkquake.c < ../stk/capture.patch
sed -i 's/\.format=VK_FORMAT_R8G8B8A8_UNORM,\.samples/\.format=VK_FORMAT_R16G16B16A16_SFLOAT,.samples/;s/\.blendEnable=VK_TRUE/\.blendEnable=VK_FALSE/' capture.c
cc -std=c17 -O2 -Wall -Wextra -Werror capture.c -lvulkan -o capture
# Set VK_DRIVER_FILES and if needed LD_LIBRARY_PATH for Mesa RADV 25.0.7.
MESA_SHADER_CACHE_DISABLE=true RADV_FORCE_FAMILY=NAVI21 ./capture probe.vert.spv probe.frag.spv
python3 ../extract_radv_words.py quake-1-2.txt captured.bin
cmp captured.bin gfx1030.bin
python3 lift.py gfx1030.bin hlsl ripples.hlsl
dxc -T ps_6_0 -E mainPS -Ges -Fo ripples.dxil ripples.hlsl
# Optional OpenGL comparison (requires moderngl, numpy and pillow):
LIBGL_ALWAYS_SOFTWARE=1 python3 -B compare.py
```

With a 128×128 target and 12 steps, the tests compare 196,608 pixels including an impulse near the edge. For D3D12 WARP, from the repository root run `build.bat --rdna2-probe --hsaco`, then `build\bin\rdna2_night_textures.exe --openmw-ripples openmw-ripples`.
