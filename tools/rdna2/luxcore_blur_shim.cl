static inline size_t probe_global_id(uint dim) {
    return dim == 0 ? (size_t)__builtin_amdgcn_workgroup_id_x() * 256u +
                      (size_t)__builtin_amdgcn_workitem_id_x() : 0u;
}
#define get_global_id probe_global_id
#define VLOAD3F(p) ((float3)((p)[0], (p)[1], (p)[2]))
#define VSTORE3F(v, p) do { float3 t = (v); (p)[0] = t.x; (p)[1] = t.y; (p)[2] = t.z; } while (0)
#define TO_FLOAT3(x) ((float3)(x))
#define __kernel __attribute__((reqd_work_group_size(256, 1, 1))) __kernel
#include "third_party/luxcore/plugin_gaussianblur3x3_funcs.cl"
