.text
// Synthetic gfx1030 fragment, 128 threads in two full wave64s.
// s[0:1]: input base; s[2:3]: output base; s8: logical element count.
// v2: workgroup thread ID; v5: global element index.
v_lshlrev_b32_e32 v6, 2, v5
v_mov_b32_e32 v0, 0
v_cmp_lt_u32_e64 s[4:5], v5, s8
s_and_saveexec_b64 s[6:7], s[4:5]
global_load_dword v0, v6, s[0:1]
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
global_store_dword v6, v1, s[2:3]
s_waitcnt_vscnt null, 0
s_mov_b64 exec, s[6:7]
s_endpgm
