# SuperTuxKart motion blur (RDNA 2)

The shader and its include originate from
[SuperTuxKart b2a9f223](https://github.com/supertuxkart/stk-code/tree/b2a9f223326422aa2dd4eea28319b0c5115fde03/data/shaders).
Upstream source and licensing are in `upstream/`. The source math is unchanged;
`prepare.py` expands the game's include and adapts its OpenGL uniforms and sampler
bindings for a standalone Vulkan capture. No game assets are bundled.

`lift.py` reads real little-endian GFX1030 fragment instruction words, with a
strict capture/ABI guard. It lowers scalar uniform-buffer loads, arithmetic,
two texture inputs, nine samples and the packed FP16 MRT export. The descriptor
layout is not inferred for unrelated binaries. It assumes a fullscreen single
sample draw and finite, well-defined inputs. Bind the 224-byte parameter block
in GLSL column-major layout, color at t0/s0 and depth at t1/s1. D3D12 callers
must match coordinate conventions for the color/depth captures and matrices.

Run in this directory (or copy the fixture directory into scratch):

```sh
python3 prepare.py
python3 lift.py stk-gfx1030.bin glsl stk-lift.frag
python3 lift.py stk-gfx1030.bin hlsl stk-lift.hlsl
python3 -m pip install moderngl numpy pillow
LIBGL_ALWAYS_SOFTWARE=1 python3 compare.py
dxc -T ps_6_0 -E mainPS -Ges -Fo stk.dxil stk-lift.hlsl
```

Mesa llvmpipe compared 460,800 pixels across eight synthetic frames with color,
depth, camera motion and a no-boost control (maximum absolute RGBA deviation
0.0004914). This executes the GLSL output of the machine-code lifter. DXC compiled
the HLSL output, but the DXIL has not run in D3D12/WARP or on an NVIDIA GPU.
The inputs are synthetic, not captured from a race.

To reproduce the machine code with glslang 15.2.0, Vulkan headers/loader and Mesa
RADV 25.0.7 (set VK_DRIVER_FILES and if needed LD_LIBRARY_PATH for that driver):

```sh
python3 prepare.py
glslangValidator -V --target-env vulkan1.2 -o stk.frag.spv stk-adapter.frag
glslangValidator -V --target-env vulkan1.2 -o capture.vert.spv capture.vert
patch -o capture_stk.c ../capture_vkquake.c < capture.patch
cc -std=c17 -O2 -Wall -Wextra -Werror capture_stk.c -lvulkan -o capture-stk
MESA_SHADER_CACHE_DISABLE=true RADV_FORCE_FAMILY=NAVI21 \
    ./capture-stk capture.vert.spv stk.frag.spv
python3 ../extract_radv_words.py quake-1-2.txt captured.bin
cmp captured.bin stk-gfx1030.bin
```

Captured twice byte-identically, SHA-256
`ab206b3ccf2cca6ad130460f0972524fee04ac4b2ef87e23c77b7d2cde2d98f2`.
