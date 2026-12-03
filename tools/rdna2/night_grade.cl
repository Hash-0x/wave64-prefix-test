// Treat the input and output buffers as one packed RGBA8 uint per pixel.
__attribute__((reqd_work_group_size(128, 1, 1)))
__kernel void night_grade(__global const uint *restrict src,
                          __global uint *restrict dst, uint count) {
    uint i = __builtin_amdgcn_workgroup_id_x() * 128u + __builtin_amdgcn_workitem_id_x();
    if (i < count) {
        uint p = src[i];
        uint red = (p >> 2u) & 0x3fu;
        uint green = (p >> 1u) & 0x7f00u;
        uint blue = ((p >> 1u) & 0x7f0000u) + 0x00300000u;
        dst[i] = (p & 0xff000000u) | red | green | blue;
    }
}
