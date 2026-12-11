#pragma once

#include "hir.hpp"

#include <string>
#include <vector>

namespace backend {

struct ir_diagnostic_t {
    std::string function;
    int operation = -1;
    std::string message;
};

std::vector<ir_diagnostic_t> verify_hir(const hir::module_t& module);

} // namespace backend
