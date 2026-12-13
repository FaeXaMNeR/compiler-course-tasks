#pragma once

#include "hir.hpp"

namespace backend {

struct lowering_stats_t {
    int registers_allocated = 0;
    int stack_slots_created = 0;
};

// Низкоуровневое представление: объекты либо распределяются по r[N],
// либо становятся смещениями относительно кадра стека (r[14] = bp).
lowering_stats_t lower_to_lir(hir::module_t& module);

} // namespace backend
