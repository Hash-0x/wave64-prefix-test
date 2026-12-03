// Adapt only OpenCL runtime builtins and the test dispatch shape.
// The upstream kernel body is included without edits.
static inline size_t probe_global_id(uint dim) {
    return dim == 0 ? (size_t)__builtin_amdgcn_workgroup_id_x() * 128u +
                      (size_t)__builtin_amdgcn_workitem_id_x() : 0u;
}
#define get_global_id probe_global_id
#define isinf(x) __builtin_isinf(x)
#define __kernel __attribute__((reqd_work_group_size(128, 1, 1))) __kernel
#include "third_party/luxcore/tonemap_linear_funcs.cl"
