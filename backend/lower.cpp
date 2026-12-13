#include "lower.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace backend {
namespace {

bool is_local(const hir::object_t& object) {
    return object.kind == hir::object_t::storage::local;
}

bool is_scalar(const hir::object_t& object) {
    return is_local(object) && object.storage_size == 0;
}

std::size_t align8(std::size_t value) {
    return (value + 7) / 8 * 8;
}

std::string slot_expression(int offset, std::size_t size) {
    if (size > 8) {
        // Массив/структура: выражение должно быть lvalue массива, чтобы
        // MOV(dst, object) давал адрес (decay), а LEA -- адрес объекта.
        return "(*(uint8_t(*)[" + std::to_string(size) + "])(r[14] + " +
               std::to_string(offset) + "))";
    }
    return "(*(uint64_t*)(r[14] + " + std::to_string(offset) + "))";
}

} // namespace

lowering_stats_t lower_to_lir(hir::module_t& module) {
    lowering_stats_t stats;

    for (auto& function : module.functions) {
        // Объект, на который берётся указатель, обязан жить в памяти.
        std::set<int> address_taken;
        for (const auto& op : function.operations) {
            if (op.kind == hir::op_kind::lea && op.first >= 0) {
                address_taken.insert(op.first);
            }
        }

        // Интервалы живости кандидатов в регистры.
        std::map<int, std::pair<int, int>> intervals;
        for (std::size_t i = 0; i < function.operations.size(); ++i) {
            const auto& op = function.operations[i];
            const int index = static_cast<int>(i);
            std::vector<int> operands{op.dst, op.first, op.second};
            operands.insert(operands.end(), op.args.begin(), op.args.end());
            for (int id : operands) {
                if (id < 0 || static_cast<std::size_t>(id) >= module.objects.size() ||
                    !is_scalar(module.objects[static_cast<std::size_t>(id)]) ||
                    address_taken.count(id) != 0) {
                    continue;
                }
                auto& range = intervals[id];
                if (range.first == 0 && range.second == 0 && index != 0) {
                    range.first = index;
                }
                range.second = index;
            }
        }

        // Обратные ребра делают линейный интервал недооценённым: значение,
        // используемое в условии цикла, живо и на следующей итерации.
        std::unordered_map<std::string, int> label_index;
        for (std::size_t i = 0; i < function.operations.size(); ++i) {
            if (function.operations[i].kind == hir::op_kind::label) {
                label_index[function.operations[i].text] = static_cast<int>(i);
            }
        }
        std::size_t loop_start = function.operations.size();
        for (std::size_t i = 0; i < function.operations.size(); ++i) {
            const auto& op = function.operations[i];
            if (op.kind != hir::op_kind::jmp && op.kind != hir::op_kind::br) {
                continue;
            }
            for (const auto& target : {op.text, op.text2}) {
                const auto found = label_index.find(target);
                if (found != label_index.end() &&
                    found->second <= static_cast<int>(i) &&
                    static_cast<std::size_t>(found->second) < loop_start) {
                    loop_start = static_cast<std::size_t>(found->second);
                }
            }
        }
        if (loop_start < function.operations.size()) {
            for (std::size_t i = loop_start; i < function.operations.size(); ++i) {
                const auto& op = function.operations[i];
                for (int id : {op.dst, op.first, op.second}) {
                    auto found = intervals.find(id);
                    if (found != intervals.end()) {
                        found->second.second = static_cast<int>(function.operations.size()) - 1;
                    }
                }
            }
        }

        // Параметры определены прологом ещё до первой операции: их интервал
        // начинается с нуля, иначе алгоритм может переиспользовать их регистр
        // для временного значения между определениями и первым использованием.
        for (int parameter : function.parameters) {
            auto found = intervals.find(parameter);
            if (found != intervals.end()) {
                found->second.first = 0;
            }
        }

        std::vector<int> candidates;
        for (const auto& [id, range] : intervals) {
            if (range.first <= range.second) {
                candidates.push_back(id);
            }
        }
        std::sort(candidates.begin(), candidates.end(),
                  [&](int a, int b) {
                      return intervals[a].first < intervals[b].first;
                  });

        // r[0..2] -- аргументы/результат, r[14] -- bp, r[15] -- sp.
        std::set<int> free_registers;
        for (int reg = 3; reg <= 13; ++reg) {
            free_registers.insert(reg);
        }
        std::map<int, int> register_until;   // reg -> last use
        std::map<int, int> assigned_register; // object -> reg

        for (int id : candidates) {
            const int start = intervals[id].first;
            for (auto it = register_until.begin(); it != register_until.end();) {
                if (it->second < start) {
                    free_registers.insert(it->first);
                    it = register_until.erase(it);
                } else {
                    ++it;
                }
            }
            if (free_registers.empty()) {
                continue; // достанется стековый слот
            }
            const int reg = *free_registers.begin();
            free_registers.erase(free_registers.begin());
            assigned_register[id] = reg;
            register_until[reg] = intervals[id].second;
        }

        // Слот 0 в кадре зарезервирован под сохранённый bp.
        std::size_t offset = 8;
        auto make_slot = [&](std::size_t size = 8) {
            const int slot = static_cast<int>(offset);
            offset += align8(size);
            hir::object_t object;
            object.kind = hir::object_t::storage::stack_slot;
            object.name = slot_expression(slot, size);
            return module.add_object(std::move(object));
        };

        for (int id : function.locals) {
            if (id < 0 || static_cast<std::size_t>(id) >= module.objects.size()) {
                continue;
            }
            const auto assigned = assigned_register.find(id);
            if (assigned != assigned_register.end()) {
                auto& object = module.objects[static_cast<std::size_t>(id)];
                object.kind = hir::object_t::storage::physical;
                object.name = "r[" + std::to_string(assigned->second) + "]";
                function.allocated_registers.push_back(assigned->second);
                ++stats.registers_allocated;
                continue;
            }
            auto& object = module.objects[static_cast<std::size_t>(id)];
            const std::size_t size = object.storage_size > 0
                                         ? object.storage_size
                                         : 8;
            const int slot = static_cast<int>(offset);
            offset += align8(size);
            object.kind = hir::object_t::storage::stack_slot;
            object.name = slot_expression(slot, size);
            ++stats.stack_slots_created;
        }

        // Каждый выделенный регистр caller-saved: сохраняем вокруг вызовов.
        std::sort(function.allocated_registers.begin(),
                  function.allocated_registers.end());
        function.allocated_registers.erase(
            std::unique(function.allocated_registers.begin(),
                        function.allocated_registers.end()),
            function.allocated_registers.end());
        for (int reg : function.allocated_registers) {
            const int spill = make_slot();
            function.register_spills.emplace_back(reg, spill);
        }

        hir::object_t frame_size;
        frame_size.kind = hir::object_t::storage::constant;
        frame_size.name = "frame_" + function.name;
        frame_size.value = offset;
        function.frame_size_object = module.add_object(std::move(frame_size));
    }

    return stats;
}

} // namespace backend
