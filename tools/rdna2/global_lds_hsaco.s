.text
.p2align 8
.globl global_lds_hsaco
.type global_lds_hsaco,@function
global_lds_hsaco:
    // s[0:1] is the kernarg pointer; s2 is group ID x; v0 is local ID x.
    s_load_dwordx2 s[12:13], s[0:1], 0x0
    s_load_dwordx2 s[14:15], s[0:1], 0x8
    s_load_dword s8, s[0:1], 0x10
    s_waitcnt lgkmcnt(0)
    v_mov_b32_e32 v2, v0
    s_lshl_b32 s9, s2, 7
    v_add_nc_u32_e32 v5, s9, v2
    v_lshlrev_b32_e32 v6, 2, v5
    v_mov_b32_e32 v0, 0
    v_cmp_lt_u32_e64 s[4:5], v5, s8
    s_and_saveexec_b64 s[6:7], s[4:5]
    global_load_dword v0, v6, s[12:13]
    s_waitcnt vmcnt(0)
    s_mov_b64 exec, s[6:7]
    
    v_lshlrev_b32_e32 v3, 2, v2
    ds_write_b32 v3, v0
    s_waitcnt lgkmcnt(0)
    s_barrier
    v_xor_b32_e32 v4, 64, v2
    v_lshlrev_b32_e32 v4, 2, v4
    ds_read_b32 v1, v4
    s_waitcnt lgkmcnt(0)
    
    s_and_saveexec_b64 s[6:7], s[4:5]
    global_store_dword v6, v1, s[14:15]
    s_waitcnt_vscnt null, 0
    s_mov_b64 exec, s[6:7]
    s_endpgm
.size global_lds_hsaco, .-global_lds_hsaco

.rodata
.p2align 6
.amdhsa_kernel global_lds_hsaco
    .amdhsa_group_segment_fixed_size 512
    .amdhsa_kernarg_size 24
    .amdhsa_user_sgpr_kernarg_segment_ptr 1
    .amdhsa_system_sgpr_workgroup_id_x 1
    .amdhsa_system_vgpr_workitem_id 0
    .amdhsa_wavefront_size32 0
    .amdhsa_next_free_vgpr 7
    .amdhsa_next_free_sgpr 16
.end_amdhsa_kernel

.amdgpu_metadata
---
amdhsa.version: [1, 2]
amdhsa.kernels:
  - .name: global_lds_hsaco
    .symbol: global_lds_hsaco.kd
    .kernarg_segment_size: 24
    .kernarg_segment_align: 8
    .group_segment_fixed_size: 512
    .private_segment_fixed_size: 0
    .wavefront_size: 64
    .reqd_workgroup_size: [128, 1, 1]
    .max_flat_workgroup_size: 128
    .sgpr_count: 16
    .vgpr_count: 7
    .args:
      - .name: input_values
        .size: 8
        .offset: 0
        .value_kind: global_buffer
        .address_space: global
        .actual_access: read_only
      - .name: output_values
        .size: 8
        .offset: 8
        .value_kind: global_buffer
        .address_space: global
        .actual_access: write_only
      - .name: element_count
        .size: 4
        .offset: 16
        .value_kind: by_value
...
.end_amdgpu_metadata
