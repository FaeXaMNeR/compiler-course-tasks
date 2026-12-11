#pragma once

#include "hir.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace backend {

struct basic_block_t {
    std::string label;
    int begin = -1;                // индекс первой операции в функции
    int end = -1;                  // индекс последней операции
    std::vector<std::string> successors;
    std::vector<std::string> edge_labels;
};

struct cfg_t {
    std::vector<basic_block_t> blocks;
    std::unordered_map<std::string, int> label_to_block;
};

// Разбивает линейный IR на блоки
cfg_t build_cfg(hir::function_t& function);

std::string cfg_to_dot(const hir::function_t& function, const cfg_t& cfg);

} // namespace backend
