#pragma once

#include "hir.hpp"

namespace backend {

bool translate_ast_to_hir(frontend::ast_t& ast, hir::module_t& module);

} // namespace backend
