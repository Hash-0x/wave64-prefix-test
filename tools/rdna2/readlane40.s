.text
// Synthetic gfx1030 fragment, wave64 with all lanes active.
// The test harness provides v0 and reads v1; there is no memory ABI here.
v_readlane_b32 s0, v0, 40
v_add_nc_u32_e32 v1, s0, v0
s_endpgm
