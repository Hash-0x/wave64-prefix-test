// Synthetic 1D probe; all active threads receive the same number of rounds.
__attribute__((reqd_work_group_size(128, 1, 1)))
__kernel void uniform_loop(__global const uint *restrict src,
                           __global uint *restrict dst, uint count, uint rounds) {
    uint i = __builtin_amdgcn_workgroup_id_x() * 128u + __builtin_amdgcn_workitem_id_x();
    if (i < count) {
        uint value = src[i];
        uint limit = rounds < 16u ? rounds : 16u;
        #pragma clang loop unroll(disable)
        for (uint r = 0; r < limit; ++r)
            value = (value ^ 21u) + 7u;
        dst[i] = value;
    }
}
