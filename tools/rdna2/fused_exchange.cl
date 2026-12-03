// One LDS exchange after a per-lane loop. All 128 threads rendezvous.
__attribute__((reqd_work_group_size(128, 1, 1)))
__kernel void fused_exchange(__global const uint *restrict src,
                             __global uint *restrict dst, uint count) {
    __local uint shared[128];
    uint lane = __builtin_amdgcn_workitem_id_x();
    uint i = __builtin_amdgcn_workgroup_id_x() * 128u + lane;
    uint value = 0u;
    if (i < count) {
        value = src[i];
        uint rounds = value & 31u;
        uint limit = rounds < 16u ? rounds : 16u;
        #pragma clang loop unroll(disable)
        for (uint r = 0; r < limit; ++r)
            value = (value ^ 21u) + 7u;
        value ^= 13u;
    }
    shared[lane] = value;
    __builtin_amdgcn_fence(__ATOMIC_RELEASE, "workgroup");
    __builtin_amdgcn_s_barrier();
    if (i < count)
        dst[i] = shared[lane ^ 64u];
}
