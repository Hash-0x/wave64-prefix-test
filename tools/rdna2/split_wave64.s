.text
// Synthetic gfx1030 fragment, starting with full EXEC.
// v0: input; v2: lane ID; v1: output. The reads precede divergence.
v_readlane_b32 s0, v0, 40
v_readlane_b32 s1, v0, 8
v_cmp_lt_u32_e64 s[4:5], v2, 32
s_and_saveexec_b64 s[6:7], s[4:5]
v_add_nc_u32_e32 v1, s0, v0
s_xor_b64 exec, exec, s[6:7]
v_add_nc_u32_e32 v1, s1, v0
s_mov_b64 exec, s[6:7]
s_endpgm
