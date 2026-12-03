; Small AMD PAL vertex-stage probe with an explicit input ABI.
target triple = "amdgcn-amd-amdpal"

declare void @llvm.amdgcn.exp.f32(i32 immarg, i32 immarg, float, float, float, float, i1 immarg, i1 immarg)

define amdgpu_vs void @camera_color_vs(float inreg %m00, float inreg %m01, float inreg %m02, float inreg %m03, float inreg %m10, float inreg %m11, float inreg %m12, float inreg %m13, float inreg %m20, float inreg %m21, float inreg %m22, float inreg %m23, float inreg %m30, float inreg %m31, float inreg %m32, float inreg %m33, float %x, float %y, float %z, float %red, float %green, float %blue) {
entry:
  %p00 = fmul float %x, %m00
  %p01 = fmul float %y, %m01
  %p02 = fmul float %z, %m02
  %a0 = fadd float %p00, %p01
  %b0 = fadd float %a0, %p02
  %c0 = fadd float %b0, %m03
  %p10 = fmul float %x, %m10
  %p11 = fmul float %y, %m11
  %p12 = fmul float %z, %m12
  %a1 = fadd float %p10, %p11
  %b1 = fadd float %a1, %p12
  %c1 = fadd float %b1, %m13
  %p20 = fmul float %x, %m20
  %p21 = fmul float %y, %m21
  %p22 = fmul float %z, %m22
  %a2 = fadd float %p20, %p21
  %b2 = fadd float %a2, %p22
  %c2 = fadd float %b2, %m23
  %p30 = fmul float %x, %m30
  %p31 = fmul float %y, %m31
  %p32 = fmul float %z, %m32
  %a3 = fadd float %p30, %p31
  %b3 = fadd float %a3, %p32
  %c3 = fadd float %b3, %m33
  call void @llvm.amdgcn.exp.f32(i32 32, i32 15, float %red, float %green, float %blue, float 1.0, i1 false, i1 false)
  call void @llvm.amdgcn.exp.f32(i32 12, i32 15, float %c0, float %c1, float %c2, float %c3, i1 true, i1 false)
  ret void
}
