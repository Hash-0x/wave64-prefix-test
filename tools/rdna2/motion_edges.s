.text
.p2align 8
.globl motion_edges
.type motion_edges,@function
motion_edges:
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
    // Four cardinal neighbours; clamp towards the texture edge per axis.
    v_add_nc_u32_e32 v4, -1, v2
    v_max_i32_e32 v4, 0, v4
    v_mov_b32_e32 v5, v3
    image_load v6, v[4:5], s[16:23] dmask:0x1 dim:2D unorm

    s_sub_u32 s8, s8, 1
    v_add_nc_u32_e32 v4, 1, v2
    v_min_u32_e32 v4, s8, v4
    image_load v7, v[4:5], s[16:23] dmask:0x1 dim:2D unorm

    v_mov_b32_e32 v4, v2
    v_add_nc_u32_e32 v5, -1, v3
    v_max_i32_e32 v5, 0, v5
    image_load v8, v[4:5], s[16:23] dmask:0x1 dim:2D unorm

    s_sub_u32 s9, s9, 1
    v_add_nc_u32_e32 v5, 1, v3
    v_min_u32_e32 v5, s9, v5
    image_load v9, v[4:5], s[16:23] dmask:0x1 dim:2D unorm

    s_waitcnt vmcnt(0)
    // Green channel as a cheap brightness proxy; max absolute gradient.
    v_bfe_u32 v6, v6, 8, 8
    v_bfe_u32 v7, v7, 8, 8
    v_bfe_u32 v8, v8, 8, 8
    v_bfe_u32 v9, v9, 8, 8
    v_max_u32_e32 v10, v6, v7
    v_min_u32_e32 v6, v6, v7
    v_sub_nc_u32_e32 v10, v10, v6
    v_max_u32_e32 v11, v8, v9
    v_min_u32_e32 v8, v8, v9
    v_sub_nc_u32_e32 v11, v11, v8
    v_max_u32_e32 v10, v10, v11
    v_cmp_gt_u32_e32 vcc, 28, v10
    v_mov_b32_e32 v1, 0xffecd75a
    v_cndmask_b32_e32 v0, v1, v0, vcc
    image_store v0, v[2:3], s[24:31] dmask:0x1 dim:2D unorm
    s_waitcnt_vscnt null, 0
.Ldone:
    s_endpgm
.size motion_edges, .-motion_edges

.rodata
.p2align 6
.amdhsa_kernel motion_edges
    .amdhsa_kernarg_size 24
    .amdhsa_user_sgpr_kernarg_segment_ptr 1
    .amdhsa_system_sgpr_workgroup_id_x 1
    .amdhsa_system_sgpr_workgroup_id_y 1
    .amdhsa_system_vgpr_workitem_id 1
    .amdhsa_wavefront_size32 0
    .amdhsa_next_free_vgpr 12
    .amdhsa_next_free_sgpr 32
.end_amdhsa_kernel

.amdgpu_metadata
---
amdhsa.version: [1, 2]
amdhsa.kernels:
  - .name: motion_edges
    .symbol: motion_edges.kd
    .language: Assembler
    .kernarg_segment_size: 24
    .kernarg_segment_align: 8
    .group_segment_fixed_size: 0
    .private_segment_fixed_size: 0
    .wavefront_size: 64
    .reqd_workgroup_size: [16, 8, 1]
    .max_flat_workgroup_size: 128
    .sgpr_count: 32
    .vgpr_count: 12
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
