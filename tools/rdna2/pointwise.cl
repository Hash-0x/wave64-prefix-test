// The synthetic host ABI launches x-only groups and passes two buffers and a uint.
#define GLOBAL_ID (__builtin_amdgcn_workgroup_id_x() * 128u + __builtin_amdgcn_workitem_id_x())

__attribute__((reqd_work_group_size(128, 1, 1)))
__kernel void pointwise_parity(__global const uint *restrict src,
                               __global uint *restrict dst, uint count) {
    uint i = GLOBAL_ID;
    if (i < count) {
        uint value = src[i];
        dst[i] = (value & 1u) ? value + 7u : value ^ 21u;
    }
}

__attribute__((reqd_work_group_size(128, 1, 1)))
__kernel void pointwise_threshold(__global uint *restrict dst,
                                  __global const uint *restrict src, uint count) {
    uint i = GLOBAL_ID;
    if (i < count) {
        uint value = src[i];
        dst[i] = value < 64u ? value ^ 3u : value + 11u;
    }
}
