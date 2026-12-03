; Native AMD PAL pixel-stage probe with one perspective-interpolated COLOR0.
target triple = "amdgcn-amd-amdpal"

declare float @llvm.amdgcn.interp.p1(float, i32 immarg, i32 immarg, i32)
declare float @llvm.amdgcn.interp.p2(float, float, i32 immarg, i32 immarg, i32)
declare void @llvm.amdgcn.exp.f32(i32 immarg, i32 immarg, float, float, float, float, i1 immarg, i1 immarg)

define amdgpu_ps void @camera_color_ps(i32 inreg %mask, float %i, float %j) {
entry:
  %r1 = call float @llvm.amdgcn.interp.p1(float %i, i32 0, i32 0, i32 %mask)
  %r2 = call float @llvm.amdgcn.interp.p2(float %r1, float %j, i32 0, i32 0, i32 %mask)
  %g1 = call float @llvm.amdgcn.interp.p1(float %i, i32 1, i32 0, i32 %mask)
  %g2 = call float @llvm.amdgcn.interp.p2(float %g1, float %j, i32 1, i32 0, i32 %mask)
  %b1 = call float @llvm.amdgcn.interp.p1(float %i, i32 2, i32 0, i32 %mask)
  %b2 = call float @llvm.amdgcn.interp.p2(float %b1, float %j, i32 2, i32 0, i32 %mask)
  %rf = fmul float %r2, 255.0
  %gf = fmul float %g2, 255.0
  %bf = fmul float %b2, 255.0
  %rr = fadd float %rf, 0.5
  %gr = fadd float %gf, 0.5
  %br = fadd float %bf, 0.5
  %ri = fptoui float %rr to i32
  %gi = fptoui float %gr to i32
  %bi = fptoui float %br to i32
  %gs = shl i32 %gi, 8
  %bs = shl i32 %bi, 16
  %rg = or i32 %ri, %gs
  %rgb = or i32 %rg, %bs
  %rgba = or i32 %rgb, -16777216
  %bits = bitcast i32 %rgba to float
  call void @llvm.amdgcn.exp.f32(i32 0, i32 1, float %bits, float undef, float undef, float undef, i1 true, i1 true)
  ret void
}
