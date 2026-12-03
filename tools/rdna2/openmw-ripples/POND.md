# Combined OpenMW pond fixture

This WARP-only demo combines the machine-code-derived [ripple update](README.md)
and [dielectric Fresnel](../openmw/README.md) in an original procedural 3D pond.
The camera moves and two balls strike the water at frame 2 and another at frame 6; each impulse is
generated from the translated OpenMW impact fragment (reference path uses an independent equivalent). The latest ripple normal texture is read by the
pond pass in the same Direct3D command list without CPU readback between passes.
Reference and translated paths update independent textures.

The scene rays, sphere, backdrop, refraction approximation and shading are new fixture HLSL,
not translated OpenMW code. The scene invokes the captured Fresnel shader's
alpha output with a small positional-input adapter; it ignores the captured
standalone RGB output. This is not a playable OpenMW scene and does not
benchmark frame rate or NVIDIA hardware.

From the repo root on Windows:

```bat
build.bat --rdna2-probe --hsaco
build\bin\rdna2_night_textures.exe --openmw-pond openmw-pond
```

The check compares 12 RGB+alpha outputs at 320×180 against the independent
reference path. It also checks that disabling the ripple normals changes
visible water pixels only after the impact. In each output frame, `antes.ppm`
is the no-ripple control and `despues.ppm` is the translated path.

## Compute route

```bat
build\bin\rdna2_night_textures.exe --openmw-pond-compute openmw-pond-compute
```

This route uses the [lifted core compute waves](../openmw-compute/README.md)
instead of the compatibility fragment pass. On a single D3D12 command list,
the translated impact pass writes an RGBA16F render target, the compute pass
reads it as an SRV and writes the next state via an RGBA16F UAV, and the pond
fragment reads that next state as an SRV. The graphics and compute root
signatures are separate. State transitions make writes visible to the next
stage. Readback copies are for diagnostic comparison, not inputs to any pass.

The independent reference uses the same core compute stencil (integral
two-texel offsets and zero extension). The old compatibility route samples at
1.5 texels with linear filtering and clamp addressing, so no equivalence
between the two algorithms is claimed. Both routes remain in the workflow.
