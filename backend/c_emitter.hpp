#pragma once

#include "hir.hpp"

#include <ostream>

namespace backend {

void emit_c(const hir::module_t& module, std::ostream& out);

} // namespace backend
