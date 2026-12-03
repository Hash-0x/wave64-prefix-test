.text
.p2align 8
.globl night_grade_image
.type night_grade_image,@function
night_grade_image:
    // SGPRs 0:1 hold kernarg; s2/s3 are group IDs; v0/v1 are local IDs.
    s_load_dwordx4 s[4:7], s[0:1], 0
    s_load_dwordx2 s[8:9], s[0:1], 16
    v_lshl_or_b32 v2, s2, 4, v0
    v_lshl_or_b32 v3, s3, 3, v1
    s_waitcnt lgkmcnt(0)
    s_load_dwordx8 s[16:23], s[4:5], 0
    s_load_dwordx8 s[24:31], s[6:7], 0
    s_waitcnt lgkmcnt(0)
    v_cmp_lt_u32_e64 s[10:11], v2, s8
    v_cmp_lt_u32_e64 s[12:13], v3, s9
    s_and_b64 s[10:11], s[10:11], s[12:13]
    s_and_saveexec_b64 s[14:15], s[10:11]
    s_cbranch_execz .Ldone

    image_load v0, v[2:3], s[16:23] dmask:0x1 dim:2D unorm
    s_waitcnt vmcnt(0)
    v_lshrrev_b32_e32 v1, 1, v0
    v_and_b32_e32 v4, 0xff000000, v0
    v_bfe_u32 v0, v0, 2, 6
    v_and_b32_e32 v5, 0x7f00, v1
    v_and_or_b32 v1, 0x7f0000, v1, v4
    v_or3_b32 v0, v1, v5, v0
    v_add_nc_u32_e32 v0, 0x300000, v0
    image_store v0, v[2:3], s[24:31] dmask:0x1 dim:2D unorm
    s_waitcnt_vscnt null, 0
.Ldone:
    s_endpgm
.size night_grade_image, .-night_grade_image

.rodata
.p2align 6
.amdhsa_kernel night_grade_image
    .amdhsa_kernarg_size 24
    .amdhsa_user_sgpr_kernarg_segment_ptr 1
    .amdhsa_system_sgpr_workgroup_id_x 1
    .amdhsa_system_sgpr_workgroup_id_y 1
    .amdhsa_system_vgpr_workitem_id 1
    .amdhsa_wavefront_size32 0
    .amdhsa_next_free_vgpr 6
    .amdhsa_next_free_sgpr 32
.end_amdhsa_kernel

.amdgpu_metadata
---
amdhsa.version: [1, 2]
amdhsa.kernels:
  - .name: night_grade_image
    .symbol: night_grade_image.kd
    .language: Assembler
    .kernarg_segment_size: 24
    .kernarg_segment_align: 8
    .group_segment_fixed_size: 0
    .private_segment_fixed_size: 0
    .wavefront_size: 64
    .reqd_workgroup_size: [16, 8, 1]
    .max_flat_workgroup_size: 128
    .sgpr_count: 32
    .vgpr_count: 6
    .args:
      - .name: src
        .size: 8
        .offset: 0
        .value_kind: image
        .type_name: image2d_t
        .access: read_only
      - .name: dst
        .size: 8
        .offset: 8
        .value_kind: image
        .type_name: image2d_t
        .access: write_only
      - .name: width
        .size: 4
        .offset: 16
        .value_kind: by_value
      - .name: height
        .size: 4
        .offset: 20
        .value_kind: by_value
...
.end_amdgpu_metadata
