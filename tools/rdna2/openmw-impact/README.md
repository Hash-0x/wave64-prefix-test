# OpenMW compatibility impact fragment

This is a fixed single-impact variant of the upstream
[OpenMW blobber fragment](https://github.com/OpenMW/openmw/blob/d82ecab60a378581bf0a5494ac67f993894d39f5/files/shaders/compatibility/ripples_blobber.frag),
with one position (54,72), a 4-texel base size, a 128×128 texture and zero frame offset and
simulation time for the fixture. The upstream implementation supports dynamic
positions and an animated radius; those are not covered by this capture.
See [GPL-3](../openmw/COPYING).

Use the Vulkan capture commands from [the ripple fixture](../openmw-ripples/README.md);
run this directory's `prepare.py` instead. The same shared lifter accepts this
GFX1030 capture and preserves the source sample, radial calculation and the signed
FP16 export. Run `LIBGL_ALWAYS_SOFTWARE=1 python3 -B compare.py` with NumPy and
ModernGL to compare the lifted GLSL against the upstream source.

The [combined pond](../openmw-ripples/POND.md) now injects the impact on the GPU
using the translated DXIL. The simulation samples that output on the same
command list. The local CPU only seeds both initially flat surfaces and reads
the test outputs for validation.

## Dynamic impacts

`prepare_dynamic.py` preserves the original loop and temporal multiplier.
It binds a 64-byte std140 uniform block (three vec3 positions/radii at
16-byte stride, signed count at byte 48, time at byte 52, vec2 offset at
byte 56). The fixture clamps runtime counts to 0–3. The captured RDNA 2
program preserves a backward branch and two hardware sine operations
in turns. `lift_dynamic.py` checks the binary and the loop targets, lowers
the indexed scalar uniform load and integer loop, and emits GLSL/HLSL,
converting turns to radians for the target sine. The general upstream
100-position capacity is not claimed.

Rebuild the capture using the commands linked above, changing the
preparation script to `prepare_dynamic.py`. The output is
`dynamic-gfx1030.bin`. `compare_dynamic.py` checks all four counts with
three times and two offsets: 393,216 pixels. The pond test uses two overlapping
impacts at step 2 and a third adjacent to the edge at step 6, compares intermediate
impact textures and the rendered result, and checks both footprints explicitly.
