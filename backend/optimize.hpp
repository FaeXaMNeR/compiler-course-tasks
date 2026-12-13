#pragma once

#include "hir.hpp"

namespace backend {

struct optimization_stats_t {
    int constant_folded = 0;
    int algebra_simplified = 0;
    int dead_removed = 0;
    int strength_reduced = 0;
    int unreachable_removed = 0;
};

optimization_stats_t optimize_hir(hir::module_t& module);

} // namespace backend
