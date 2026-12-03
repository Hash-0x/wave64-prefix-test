# OpenMW water: dielectric Fresnel

Bounded test for the original
[OpenMW Fresnel GLSL](https://github.com/OpenMW/openmw/blob/d82ecab60a378581bf0a5494ac67f993894d39f5/files/shaders/lib/water/fresnel.glsl)
used by the
[water fragment](https://github.com/OpenMW/openmw/blob/d82ecab60a378581bf0a5494ac67f993894d39f5/files/shaders/compatibility/water.frag#L155-L162).
The unmodified function is distributed with its upstream GPL-3 license.
The adapter supplies incidence cosine and refractive index from screen
coordinates. Two constant colors represent the reflected and refracted
components. This does not port the entire water shader, other passes or the game.

Mesa RADV 25.0.7 with null NAVI21 generated the captured GFX1030 fragment.
The lifter reads machine words, decodes the captured EXEC branch/else, arithmetic,
saturation and packed half exports, and emits GLSL or HLSL. Its ABI is specific
to this fixture, not a general RDNA2 disassembler.

From this directory:
```sh
cat wrapper.frag fresnel.glsl > probe.frag
glslangValidator -V --target-env vulkan1.2 -o probe.frag.spv probe.frag
glslangValidator -V --target-env vulkan1.2 -o probe.vert.spv ../stk/capture.vert
cc -std=c17 -O2 -Wall -Wextra -Werror ../capture_vkquake.c -lvulkan -o capture
# Set VK_DRIVER_FILES and, if necessary, LD_LIBRARY_PATH for RADV 25.0.7.
MESA_SHADER_CACHE_DISABLE=true RADV_FORCE_FAMILY=NAVI21 ./capture probe.vert.spv probe.frag.spv
python3 ../extract_radv_words.py quake-1-2.txt captured.bin
cmp captured.bin openmw-fresnel-gfx1030.bin
python3 lift.py openmw-fresnel-gfx1030.bin hlsl lifted.hlsl
dxc -T ps_6_0 -E mainPS -Ges -Fo probe.dxil lifted.hlsl
# Optional OpenGL comparison (requires moderngl, numpy and pillow):
LIBGL_ALWAYS_SOFTWARE=1 python3 compare.py
```

On Windows, run `build.bat --rdna2-probe --hsaco` from the repository root,
then `build\bin\rdna2_night_textures.exe --openmw-fresnel openmw-fresnel`.
Both tests compare 32,768 pixels including total internal reflection and
low-reflection cases.
