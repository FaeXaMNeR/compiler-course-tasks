#include "optimize.hpp"

#include "cfg.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace backend {
namespace {

using hir::op_kind;

class optimizer_t {
public:
    explicit optimizer_t(hir::module_t& module) : module_(module) {
        for (std::size_t i = 0; i < module_.objects.size(); ++i) {
            const auto& object = module_.objects[i];
            if (object.kind == hir::object_t::storage::constant &&
                constants_.find(object.value) == constants_.end()) {
                constants_[object.value] = static_cast<int>(i);
            }
        }
    }

    optimization_stats_t run() {
        for (auto& function : module_.functions) {
            optimize_function(function);
        }
        return stats_;
    }

private:
    int constant(uint64_t value) {
        const auto found = constants_.find(value);
        if (found != constants_.end()) {
            return found->second;
        }
        hir::object_t object;
        object.kind = hir::object_t::storage::constant;
        object.name = "oc" + std::to_string(constants_.size());
        object.value = value;
        const int id = module_.add_object(std::move(object));
        constants_[value] = id;
        return id;
    }

    bool is_local_scalar(int id) const {
        return id >= 0 && static_cast<std::size_t>(id) < module_.objects.size() &&
               module_.objects[static_cast<std::size_t>(id)].kind ==
                   hir::object_t::storage::local &&
               module_.objects[static_cast<std::size_t>(id)].storage_size == 0;
    }

    std::optional<uint64_t> value_of(
        int id, const std::unordered_map<int, uint64_t>& known) const {
        if (id < 0) {
            return std::nullopt;
        }
        const auto it = known.find(id);
        if (it != known.end()) {
            return it->second;
        }
        if (static_cast<std::size_t>(id) < module_.objects.size() &&
            module_.objects[static_cast<std::size_t>(id)].kind ==
                hir::object_t::storage::constant) {
            return module_.objects[static_cast<std::size_t>(id)].value;
        }
        return std::nullopt;
    }

    static bool is_boundary(op_kind kind) {
        return kind == op_kind::label || kind == op_kind::jmp ||
               kind == op_kind::br || kind == op_kind::call ||
               kind == op_kind::call_ptr || kind == op_kind::ret;
    }

    bool is_removable(op_kind kind) const {
        switch (kind) {
        case op_kind::mov:
        case op_kind::constant:
        case op_kind::add:
        case op_kind::sub:
        case op_kind::mul:
        case op_kind::div_:
        case op_kind::mod:
        case op_kind::and_:
        case op_kind::or_:
        case op_kind::xor_:
        case op_kind::shl:
        case op_kind::shr:
        case op_kind::not_:
        case op_kind::neg:
        case op_kind::cmp_eq:
        case op_kind::cmp_ne:
        case op_kind::cmp_lt:
        case op_kind::cmp_le:
        case op_kind::cmp_gt:
        case op_kind::cmp_ge:
        case op_kind::lea:
        case op_kind::load8:
        case op_kind::load32:
        case op_kind::load64:
        case op_kind::elem_ptr:
        case op_kind::field_ptr:
        case op_kind::cast_i32:
        case op_kind::cast_char:
        case op_kind::cast_bool:
            return true;
        default:
            return false;
        }
    }

    // Замена известных значений в операндах
    int replace_value(int id, const std::unordered_map<int, uint64_t>& known,
                      bool& changed) {
        const auto value = value_of(id, known);
        if (!value) {
            return id;
        }
        const int replacement = constant(*value);
        if (replacement != id) {
            changed = true;
        }
        return replacement;
    }

    void rewrite_operands(hir::operation_t& op,
                          const std::unordered_map<int, uint64_t>& known,
                          bool& changed) {
        switch (op.kind) {
        case op_kind::mov:
        case op_kind::not_:
        case op_kind::neg:
        case op_kind::cast_i32:
        case op_kind::cast_char:
        case op_kind::cast_bool:
        case op_kind::br:
            op.first = replace_value(op.first, known, changed);
            break;
        case op_kind::add:
        case op_kind::sub:
        case op_kind::mul:
        case op_kind::div_:
        case op_kind::mod:
        case op_kind::and_:
        case op_kind::or_:
        case op_kind::xor_:
        case op_kind::shl:
        case op_kind::shr:
        case op_kind::cmp_eq:
        case op_kind::cmp_ne:
        case op_kind::cmp_lt:
        case op_kind::cmp_le:
        case op_kind::cmp_gt:
        case op_kind::cmp_ge:
            op.first = replace_value(op.first, known, changed);
            op.second = replace_value(op.second, known, changed);
            break;
        case op_kind::store8:
        case op_kind::store32:
        case op_kind::store64:
            op.first = replace_value(op.first, known, changed);
            break;
        case op_kind::elem_ptr:
            op.second = replace_value(op.second, known, changed);
            break;
        default:
            break;
        }
    }

    void make_mov(hir::operation_t& op, int source, bool& changed) {
        op.kind = op_kind::mov;
        op.first = source;
        op.second = -1;
        changed = true;
        ++stats_.algebra_simplified;
    }

    void make_constant(hir::operation_t& op, uint64_t value, bool& changed) {
        make_mov(op, constant(value), changed);
    }

    // Возвращает true, если операцию можно вообще удалить (mov x, x).
    bool simplify_algebra(hir::operation_t& op,
                          const std::unordered_map<int, uint64_t>& known,
                          bool& changed) {
        using hir::op_kind;
        const auto first = value_of(op.first, known);
        const auto second = value_of(op.second, known);
        const bool same = op.first >= 0 && op.first == op.second;

        if (op.kind == op_kind::mov) {
            return op.dst == op.first;
        }
        switch (op.kind) {
        case op_kind::add:
            if (second && *second == 0) make_mov(op, op.first, changed);
            else if (first && *first == 0) make_mov(op, op.second, changed);
            break;
        case op_kind::sub:
            if (second && *second == 0) make_mov(op, op.first, changed);
            else if (same) make_constant(op, 0, changed);
            break;
        case op_kind::mul:
            if (second && *second == 1) make_mov(op, op.first, changed);
            else if (first && *first == 1) make_mov(op, op.second, changed);
            else if ((second && *second == 0) || (first && *first == 0))
                make_constant(op, 0, changed);
            break;
        case op_kind::div_:
            if (second && *second == 1) make_mov(op, op.first, changed);
            break;
        case op_kind::mod:
            if (second && *second == 1) make_constant(op, 0, changed);
            break;
        case op_kind::and_:
            if ((second && *second == 0) || (first && *first == 0))
                make_constant(op, 0, changed);
            else if (same) make_mov(op, op.first, changed);
            break;
        case op_kind::or_:
            if (second && *second == 0) make_mov(op, op.first, changed);
            else if (first && *first == 0) make_mov(op, op.second, changed);
            else if (same) make_mov(op, op.first, changed);
            break;
        case op_kind::xor_:
            if (second && *second == 0) make_mov(op, op.first, changed);
            else if (first && *first == 0) make_mov(op, op.second, changed);
            else if (same) make_constant(op, 0, changed);
            break;
        case op_kind::shl:
        case op_kind::shr:
            if (second && *second == 0) make_mov(op, op.first, changed);
            break;
        case op_kind::cmp_eq:
            if (same) make_constant(op, 1, changed);
            break;
        case op_kind::cmp_ne:
            if (same) make_constant(op, 0, changed);
            break;
        default:
            break;
        }
        return false;
    }

    bool fold_constants(hir::operation_t& op,
                        const std::unordered_map<int, uint64_t>& known,
                        bool& changed) {
        const auto a = value_of(op.first, known);
        const auto b = value_of(op.second, known);
        if (!a) {
            return false;
        }

        const bool binary =
            (op_kind::add <= op.kind && op.kind <= op_kind::shr) ||
            (op_kind::cmp_eq <= op.kind && op.kind <= op_kind::cmp_ge);
        if (binary && !b) {
            return false;
        }

        uint64_t result = 0;
        bool ok = true;
        switch (op.kind) {
        case op_kind::add: result = *a + *b; break;
        case op_kind::sub: result = *a - *b; break;
        case op_kind::mul: result = *a * *b; break;
        case op_kind::div_:
            if (*b != 0) result = *a / *b; else ok = false;
            break;
        case op_kind::mod:
            if (*b != 0) result = *a % *b; else ok = false;
            break;
        case op_kind::and_: result = *a & *b; break;
        case op_kind::or_:  result = *a | *b; break;
        case op_kind::xor_: result = *a ^ *b; break;
        case op_kind::shl:  result = *a << *b; break;
        case op_kind::shr:  result = *a >> *b; break;
        case op_kind::not_: result = ~*a; break;
        case op_kind::neg:  result = static_cast<uint64_t>(-static_cast<int64_t>(*a)); break;
        case op_kind::cast_i32:  result = static_cast<uint32_t>(static_cast<int32_t>(*a)); break;
        case op_kind::cast_char: result = static_cast<uint8_t>(*a); break;
        case op_kind::cast_bool: result = *a != 0; break;
        case op_kind::cmp_eq: result = a == b; break;
        case op_kind::cmp_ne: result = a != b; break;
        case op_kind::cmp_lt: result = a < b; break;
        case op_kind::cmp_le: result = a <= b; break;
        case op_kind::cmp_gt: result = a > b; break;
        case op_kind::cmp_ge: result = a >= b; break;
        default: return false;
        }
        if (!ok) {
            return false;
        }
        op.kind = op_kind::mov;
        op.first = constant(result);
        op.second = -1;
        ++stats_.constant_folded;
        changed = true;
        return true;
    }

    static bool power_of_two(uint64_t value) {
        return value > 1 && (value & (value - 1)) == 0;
    }

    static int log2_exact(uint64_t value) {
        int result = 0;
        while (value > 1) {
            value >>= 1;
            ++result;
        }
        return result;
    }

    // Замена умножения/деления на степень двойки сдвигом, а также x*5 -> (x<<2)+x.
    bool strength_reduce(const hir::operation_t& op,
                         const std::unordered_map<int, uint64_t>& known,
                         bool& changed,
                         std::vector<hir::operation_t>& replacements) {
        auto factor = value_of(op.second, known);
        int variable = op.first;
        if (!factor && op.kind == op_kind::mul) {
            factor = value_of(op.first, known);
            variable = op.second;
        }
        if (!factor || variable < 0) {
            return false;
        }

        const uint64_t value = *factor;
        if (op.kind == op_kind::mul && power_of_two(value)) {
            auto shift = op;
            shift.kind = op_kind::shl;
            shift.first = variable;
            shift.second = constant(log2_exact(value));
            replacements.push_back(shift);
            ++stats_.strength_reduced;
            changed = true;
            return true;
        }
        if (op.kind == op_kind::div_ && power_of_two(value)) {
            auto shift = op;
            shift.kind = op_kind::shr;
            shift.second = constant(log2_exact(value));
            replacements.push_back(shift);
            ++stats_.strength_reduced;
            changed = true;
            return true;
        }
        if (op.kind == op_kind::mod && power_of_two(value)) {
            auto mask = op;
            mask.kind = op_kind::and_;
            mask.second = constant(value - 1);
            replacements.push_back(mask);
            ++stats_.strength_reduced;
            changed = true;
            return true;
        }
        if (op.kind == op_kind::mul && (value == 3 || value == 5)) {
            const int shift_amount = value == 3 ? 1 : 2;
            auto shift = op;
            shift.kind = op_kind::shl;
            shift.first = variable;
            shift.second = constant(shift_amount);
            replacements.push_back(shift);

            auto add = op;
            add.kind = op_kind::add;
            add.first = op.dst;
            add.second = variable;
            replacements.push_back(add);

            ++stats_.strength_reduced;
            changed = true;
            return true;
        }
        return false;
    }

    void update_known(const hir::operation_t& op,
                      std::unordered_map<int, uint64_t>& known) const {
        if (!is_local_scalar(op.dst)) {
            return;
        }
        if (op.kind == op_kind::mov) {
            const auto value = value_of(op.first, known);
            if (value) {
                known[op.dst] = *value;
                return;
            }
        }
        known.erase(op.dst);
    }

    int eliminate_dead(hir::function_t& function) const {
        std::unordered_map<int, int> uses;
        for (const auto& op : function.operations) {
            for (int operand : {op.first, op.second}) {
                if (operand >= 0) {
                    ++uses[operand];
                }
            }
            for (int operand : op.args) {
                if (operand >= 0) {
                    ++uses[operand];
                }
            }
        }

        std::vector<hir::operation_t> kept;
        int removed = 0;
        for (const auto& op : function.operations) {
            const bool is_parameter =
                std::find(function.parameters.begin(), function.parameters.end(),
                          op.dst) != function.parameters.end();
            const bool dead = is_removable(op.kind) && is_local_scalar(op.dst) &&
                              !is_parameter && uses[op.dst] == 0;
            if (dead) {
                ++removed;
            } else {
                kept.push_back(op);
            }
        }
        function.operations = std::move(kept);
        return removed;
    }

    int eliminate_unreachable(hir::function_t& function) {
        if (function.operations.empty()) {
            return 0;
        }
        const auto cfg = build_cfg(function);
        if (cfg.blocks.empty()) {
            return 0;
        }

        std::vector<bool> reachable(cfg.blocks.size(), false);
        std::vector<int> worklist{0};
        reachable[0] = true;
        while (!worklist.empty()) {
            const int current = worklist.back();
            worklist.pop_back();
            for (const auto& label : cfg.blocks[static_cast<std::size_t>(current)].successors) {
                const auto found = cfg.label_to_block.find(label);
                if (found != cfg.label_to_block.end() &&
                    !reachable[static_cast<std::size_t>(found->second)]) {
                    reachable[static_cast<std::size_t>(found->second)] = true;
                    worklist.push_back(found->second);
                }
            }
        }

        std::vector<bool> remove(function.operations.size(), false);
        for (std::size_t i = 0; i < cfg.blocks.size(); ++i) {
            if (reachable[i]) {
                continue;
            }
            const auto& block = cfg.blocks[i];
            for (int at = block.begin; at <= block.end; ++at) {
                if (at >= 0 && static_cast<std::size_t>(at) < remove.size()) {
                    remove[static_cast<std::size_t>(at)] = true;
                }
            }
        }

        std::vector<hir::operation_t> kept;
        int removed = 0;
        for (std::size_t i = 0; i < function.operations.size(); ++i) {
            if (remove[i]) {
                ++removed;
            } else {
                kept.push_back(function.operations[i]);
            }
        }
        function.operations = std::move(kept);
        return removed;
    }

    void optimize_function(hir::function_t& function) {
        for (int iteration = 0; iteration < 5; ++iteration) {
            bool changed = false;
            std::unordered_map<int, uint64_t> known;
            std::vector<hir::operation_t> result;

            for (auto op : function.operations) {
                if (is_boundary(op.kind)) {
                    known.clear();
                }
                rewrite_operands(op, known, changed);
                std::vector<hir::operation_t> replacements;
                if (strength_reduce(op, known, changed, replacements)) {
                    for (auto& replacement : replacements) {
                        update_known(replacement, known);
                        result.push_back(std::move(replacement));
                    }
                    continue;
                }
                if (simplify_algebra(op, known, changed)) {
                    changed = true;
                    continue;
                }
                fold_constants(op, known, changed);
                update_known(op, known);
                result.push_back(std::move(op));
            }

            const bool algebra_or_folding = changed;
            function.operations = std::move(result);

            const int removed = eliminate_dead(function);
            stats_.dead_removed += removed;
            const int unreachable = eliminate_unreachable(function);
            stats_.unreachable_removed += unreachable;
            if (removed > 0 || unreachable > 0) {
                changed = true;
            }
            if (!changed) {
                (void)algebra_or_folding;
                break;
            }
        }
    }

    hir::module_t& module_;
    std::unordered_map<uint64_t, int> constants_;
    optimization_stats_t stats_;
};

} // namespace

optimization_stats_t optimize_hir(hir::module_t& module) {
    return optimizer_t(module).run();
}

} // namespace backend
