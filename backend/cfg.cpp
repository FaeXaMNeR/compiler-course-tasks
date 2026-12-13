#include "cfg.hpp"

#include "graph.hpp"

#include <algorithm>
#include <sstream>
#include <string>
#include <unordered_set>

namespace backend {
namespace {

using hir::op_kind;

bool is_terminator(op_kind kind) {
    return kind == op_kind::jmp || kind == op_kind::br ||
           kind == op_kind::ret || kind == op_kind::call ||
           kind == op_kind::call_ptr;
}

std::string make_label(const std::unordered_set<std::string>& used, int& counter) {
    std::string label;
    do {
        label = "Lcfg" + std::to_string(counter++);
    } while (used.count(label) != 0);
    return label;
}

hir::operation_t label_op(const std::string& label) {
    hir::operation_t op;
    op.kind = op_kind::label;
    op.text = label;
    return op;
}

} // namespace

cfg_t build_cfg(hir::function_t& function) {
    std::unordered_set<std::string> used_labels;
    for (const auto& op : function.operations) {
        if (op.kind == op_kind::label) {
            used_labels.insert(op.text);
        }
    }
    int counter = 0;

    /* 
     *  Проход 1: гарантируем, что каждый блок начинается с метки, и что после
     *  перехода, за которым нет метки, метка вставлена.
    */
    std::vector<hir::operation_t> normalized;
    if (function.operations.empty() ||
        function.operations.front().kind != op_kind::label) {
        const std::string entry = make_label(used_labels, counter);
        used_labels.insert(entry);
        normalized.push_back(label_op(entry));
    }
    for (std::size_t i = 0; i < function.operations.size(); ++i) {
        const auto op = function.operations[i];
        normalized.push_back(op);
        if (!is_terminator(op.kind)) {
            continue;
        }
        const bool has_next = i + 1 < function.operations.size();
        const bool next_is_label =
            has_next && function.operations[i + 1].kind == op_kind::label;
        if (has_next && !next_is_label) {
            const std::string label = make_label(used_labels, counter);
            used_labels.insert(label);
            normalized.push_back(label_op(label));
        }
    }
    function.operations = std::move(normalized);

    // Проход 2: режем на блоки по меткам и переходам.
    cfg_t cfg;
    int current = -1;
    for (std::size_t i = 0; i < function.operations.size(); ++i) {
        const auto& op = function.operations[i];
        if (op.kind == op_kind::label) {
            basic_block_t block;
            block.label = op.text;
            block.begin = static_cast<int>(i);
            block.end = static_cast<int>(i);
            cfg.blocks.push_back(std::move(block));
            current = static_cast<int>(cfg.blocks.size()) - 1;
            continue;
        }
        if (current < 0) {
            basic_block_t block;
            block.label = make_label(used_labels, counter);
            used_labels.insert(block.label);
            block.begin = static_cast<int>(i);
            block.end = static_cast<int>(i);
            cfg.blocks.push_back(std::move(block));
            current = static_cast<int>(cfg.blocks.size()) - 1;
        }
        cfg.blocks[static_cast<std::size_t>(current)].end = static_cast<int>(i);
        if (is_terminator(op.kind)) {
            current = -1;
        }
    }

    for (std::size_t i = 0; i < cfg.blocks.size(); ++i) {
        cfg.label_to_block[cfg.blocks[i].label] = static_cast<int>(i);
    }

    // Проход 3: связываем переходы с блоками по именам меток.
    for (std::size_t i = 0; i < cfg.blocks.size(); ++i) {
        auto& block = cfg.blocks[i];
        const auto& last = function.operations[static_cast<std::size_t>(block.end)];
        switch (last.kind) {
        case op_kind::jmp:
            block.successors.push_back(last.text);
            block.edge_labels.push_back("jmp");
            break;
        case op_kind::br:
            block.successors.push_back(last.text);
            block.edge_labels.push_back("true");
            block.successors.push_back(last.text2);
            block.edge_labels.push_back("false");
            break;
        case op_kind::call:
        case op_kind::call_ptr:
            if (i + 1 < cfg.blocks.size()) {
                block.successors.push_back(cfg.blocks[i + 1].label);
                block.edge_labels.push_back("fallthrough");
            }
            break;
        case op_kind::ret:
            break;
        default:
            // Блок без терминатора «проваливается» в следующий блок.
            if (i + 1 < cfg.blocks.size()) {
                block.successors.push_back(cfg.blocks[i + 1].label);
                block.edge_labels.push_back("fallthrough");
            }
            break;
        }
    }
    return cfg;
}

std::string cfg_to_dot(const hir::function_t& function, const cfg_t& cfg) {
    graph::orgraph_t<basic_block_t, std::string> graph;
    std::unordered_map<std::string, graph::orgraph_t<basic_block_t, std::string>::node_iterator>
        nodes;
    for (const auto& block : cfg.blocks) {
        nodes[block.label] = graph.create_node(block);
    }
    for (const auto& block : cfg.blocks) {
        const auto from = nodes.find(block.label);
        if (from == nodes.end()) {
            continue;
        }
        for (std::size_t i = 0; i < block.successors.size(); ++i) {
            const auto to = nodes.find(block.successors[i]);
            if (to == nodes.end()) {
                continue;
            }
            graph.create_edge(from->second, to->second,
                              i < block.edge_labels.size() ? block.edge_labels[i]
                                                           : "succ");
        }
    }

    std::ostringstream out;
    graph.write_dot(out,
                    [](const basic_block_t& block) {
                        return block.label + " [" + std::to_string(block.begin) +
                               ".." + std::to_string(block.end) + "]";
                    },
                    [](const std::string& edge) { return edge; });
    return out.str();
}

} // namespace backend
