.text
// Synthetic gfx1030 fragment, 128 threads in two full wave64s.
// v0: input; v2: workgroup thread ID (0–127); v1: output.
v_lshlrev_b32_e32 v3, 2, v2
ds_write_b32 v3, v0
s_waitcnt lgkmcnt(0)
s_barrier
v_xor_b32_e32 v4, 64, v2
v_lshlrev_b32_e32 v4, 2, v4
ds_read_b32 v1, v4
s_waitcnt lgkmcnt(0)
s_endpgm
