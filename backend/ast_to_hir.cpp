#include "ast_to_hir.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace backend {
namespace {

using node_it = frontend::ast_t::node_iterator;
using frontend::node_kind;
using hir::op_kind;

struct scope_t {
    scope_t* parent = nullptr;
    std::unordered_map<std::string, int> variables;

    int find(const std::string& name) const {
        const auto it = variables.find(name);
        if (it != variables.end()) {
            return it->second;
        }
        return parent != nullptr ? parent->find(name) : -1;
    }
};

class translator_t {
public:
    translator_t(frontend::ast_t& ast, hir::module_t& module)
        : ast_(ast), module_(module) {}

    bool run() {
        // Идентификаторы 0..15 зарезервированы под физические регистры.
        for (int i = 0; i < 16; ++i) {
            hir::object_t object;
            object.kind = hir::object_t::storage::physical;
            object.name = "r[" + std::to_string(i) + "]";
            module_.add_object(std::move(object));
        }

        const node_it root = ast_.nodes().begin();
        const auto tops = children(root);
        for (const node_it node : tops) {
            if (node->data().kind == node_kind::struct_decl) {
                collect_struct(node);
            } else if (node->data().kind == node_kind::function_decl) {
                register_function(node);
            }
        }
        for (const node_it node : tops) {
            if (node->data().kind == node_kind::function_decl) {
                translate_function(node);
            }
        }
        return true;
    }

private:
    static std::vector<node_it> children(node_it node) {
        std::vector<node_it> result;
        for (auto it = node->out_edges().begin(); it != node->out_edges().end(); ++it) {
            result.push_back((*it)->succ());
        }
        return result;
    }

    static std::string generated(const std::string& name) {
        return "ilyxa_" + name;
    }

    static std::string builtin(const std::string& name) {
        if (name == "prints") return "ilyxa_prints";
        if (name == "printi") return "ilyxa_printi";
        if (name == "printc") return "ilyxa_printc";
        if (name == "printb") return "ilyxa_printb";
        return generated(name);
    }

    void collect_struct(node_it node) {
        std::vector<std::pair<std::string, uint64_t>> fields;
        uint64_t offset = 0;
        for (const node_it field : children(node)) {
            if (field->data().kind == node_kind::field_decl) {
                fields.emplace_back(field->data().text, offset);
                offset += type_size(field->data().type);
            }
        }
        structs_[node->data().text] = std::move(fields);
    }

    void register_function(node_it node) {
        hir::object_t object;
        object.kind = hir::object_t::storage::function;
        object.name = "fn_" + generated(node->data().text);
        functions_[node->data().text] = module_.add_object(std::move(object));
    }

    void set_type(int id, const std::optional<frontend::type_t>& type) {
        if (type && id >= 0 && static_cast<std::size_t>(id) < module_.objects.size() &&
            module_.objects[static_cast<std::size_t>(id)].kind ==
                hir::object_t::storage::local) {
            module_.objects[static_cast<std::size_t>(id)].type = *type;
            module_.objects[static_cast<std::size_t>(id)].typed = true;
        }
    }

    int add_local(hir::function_t& function, const std::string& name,
                  const std::optional<frontend::type_t>& type = std::nullopt) {
        hir::object_t object;
        object.kind = hir::object_t::storage::local;
        object.name = name;
        if (type) {
            object.type = *type;
            object.typed = true;
        }
        const int id = module_.add_object(std::move(object));
        function.locals.push_back(id);
        return id;
    }

    int temp(hir::function_t& function,
             const std::optional<frontend::type_t>& type = std::nullopt) {
        return add_local(function, "t" + std::to_string(temp_counter_++), type);
    }

    int constant(uint64_t value) {
        const auto found = constants_.find(value);
        if (found != constants_.end()) {
            return found->second;
        }
        hir::object_t object;
        object.kind = hir::object_t::storage::constant;
        object.name = "c" + std::to_string(constants_.size());
        object.value = value;
        const int id = module_.add_object(std::move(object));
        constants_[value] = id;
        return id;
    }

    int string_object(const std::string& text) {
        hir::object_t object;
        object.kind = hir::object_t::storage::string;
        object.name = "s" + std::to_string(string_counter_++);
        object.bytes.assign(text.begin(), text.end());
        frontend::type_t array;
        frontend::type_t element;
        element.value = frontend::fundamental_type::char_;
        array.value = std::make_shared<frontend::array_type>(
            frontend::array_type{element, object.bytes.size() + 1});
        object.type = array;
        object.typed = true;
        return module_.add_object(std::move(object));
    }

    static hir::operation_t make_op(op_kind kind, int dst, int first, int second) {
        hir::operation_t op;
        op.kind = kind;
        op.dst = dst;
        op.first = first;
        op.second = second;
        return op;
    }

    void emit(hir::function_t& function, const hir::operation_t& op) {
        function.operations.push_back(op);
    }

    std::string new_label() {
        return "L" + std::to_string(label_counter_++);
    }

    void emit_label(hir::function_t& function, const std::string& label) {
        hir::operation_t op;
        op.kind = op_kind::label;
        op.text = label;
        emit(function, op);
    }

    void emit_jump(hir::function_t& function, const std::string& label) {
        hir::operation_t op;
        op.kind = op_kind::jmp;
        op.text = label;
        emit(function, op);
    }

    void emit_branch(hir::function_t& function, int flag,
                     const std::string& yes, const std::string& no) {
        hir::operation_t op = make_op(op_kind::br, -1, flag, -1);
        op.text = yes;
        op.text2 = no;
        emit(function, op);
    }

    void translate_function(node_it node) {
        hir::function_t function;
        function.name = generated(node->data().text);

        scope_t function_scope;
        std::size_t argument_index = 0;
        for (const node_it child : children(node)) {
            if (child->data().kind != node_kind::parameter_decl) {
                continue;
            }
            const int id = add_local(function, "p" + std::to_string(argument_index),
                                     child->data().type);
            function.parameters.push_back(id);
            function_scope.variables[child->data().text] = id;
            ++argument_index;
        }

        for (const node_it child : children(node)) {
            if (child->data().kind == node_kind::block) {
                translate_block(child, function_scope, function);
            }
        }
        module_.functions.push_back(std::move(function));
    }

    void translate_block(node_it node, scope_t& parent, hir::function_t& function) {
        scope_t block_scope;
        block_scope.parent = &parent;
        for (const node_it child : children(node)) {
            translate_statement(child, block_scope, function);
        }
    }

    void translate_statement(node_it node, scope_t& scope,
                             hir::function_t& function) {
        switch (node->data().kind) {
        case node_kind::block:
            translate_block(node, scope, function);
            return;
        case node_kind::var_decl: {
            const int variable = add_local(function, "v" + std::to_string(temp_counter_++),
                                           node->data().type);
            scope.variables[node->data().text] = variable;
            const auto kids = children(node);
            const bool string_init = !kids.empty() &&
                                     kids.front()->data().kind == node_kind::string_literal;
            if (!string_init && is_aggregate(node->data().type)) {
                module_.objects[static_cast<std::size_t>(variable)].storage_size =
                    static_cast<std::size_t>(type_size(node->data().type));
            }
            if (!kids.empty()) {
                const int value = expr(kids.front(), scope, function);
                emit(function, make_op(op_kind::mov, variable, value, -1));
            }
            return;
        }
        case node_kind::expr_stmt:
            for (const node_it child : children(node)) {
                expr(child, scope, function);
            }
            return;
        case node_kind::return_stmt: {
            const auto kids = children(node);
            if (!kids.empty()) {
                const int value = expr(kids.front(), scope, function);
                emit(function, make_op(op_kind::mov, 0, value, -1));
            }
            hir::operation_t op;
            op.kind = op_kind::ret;
            emit(function, op);
            return;
        }
        case node_kind::if_stmt:
            translate_if(node, scope, function);
            return;
        case node_kind::while_stmt:
            translate_while(node, scope, function);
            return;
        case node_kind::for_stmt:
            translate_for(node, scope, function);
            return;
        default:
            return;
        }
    }

    void translate_if(node_it node, scope_t& scope, hir::function_t& function) {
        const std::string end = new_label();
        const auto kids = children(node);
        if (kids.empty()) {
            return;
        }

        // Первое условие и его блок.
        const int first_condition = expr(kids.front(), scope, function);
        const std::string first_then = new_label();
        const std::string first_next = new_label();
        emit_branch(function, first_condition, first_then, first_next);
        emit_label(function, first_then);
        if (kids.size() > 1 && kids[1]->data().kind == node_kind::block) {
            translate_block(kids[1], scope, function);
        }
        emit_jump(function, end);
        emit_label(function, first_next);

        // Остальные elif-ветви.
        std::size_t index = 2;
        while (index < kids.size() &&
               kids[index]->data().kind == node_kind::elif_stmt) {
            const auto elif_kids = children(kids[index]);
            const int condition = elif_kids.empty()
                                      ? constant(1)
                                      : expr(elif_kids.front(), scope, function);
            const std::string then_label = new_label();
            const std::string next_label = new_label();
            emit_branch(function, condition, then_label, next_label);
            emit_label(function, then_label);
            if (elif_kids.size() > 1 &&
                elif_kids[1]->data().kind == node_kind::block) {
                translate_block(elif_kids[1], scope, function);
            }
            emit_jump(function, end);
            emit_label(function, next_label);
            ++index;
        }
        if (index < kids.size() && kids[index]->data().kind == node_kind::else_stmt) {
            for (const node_it child : children(kids[index])) {
                translate_statement(child, scope, function);
            }
        }
        emit_label(function, end);
    }

    void translate_while(node_it node, scope_t& scope, hir::function_t& function) {
        const std::string condition_label = new_label();
        const std::string body_label = new_label();
        const std::string end_label = new_label();
        emit_jump(function, condition_label);
        emit_label(function, condition_label);
        for (const node_it child : children(node)) {
            if (child->data().kind != node_kind::block) {
                const int condition = expr(child, scope, function);
                emit_branch(function, condition, body_label, end_label);
            }
        }
        emit_label(function, body_label);
        for (const node_it child : children(node)) {
            if (child->data().kind == node_kind::block) {
                translate_block(child, scope, function);
            }
        }
        emit_jump(function, condition_label);
        emit_label(function, end_label);
    }

    void translate_for(node_it node, scope_t& scope, hir::function_t& function) {
        scope_t for_scope;
        for_scope.parent = &scope;
        const auto kids = children(node);
        node_it condition;
        node_it step;
        bool have_condition = false;
        bool have_step = false;
        for (const node_it child : kids) {
            if (child->data().kind == node_kind::block) {
                continue;
            }
            if (child->data().kind == node_kind::var_decl) {
                translate_statement(child, for_scope, function);
            } else if (!have_condition && child->data().kind == node_kind::binary_expr &&
                       (child->data().op == "<" || child->data().op == "<=" ||
                        child->data().op == ">" || child->data().op == ">=" ||
                        child->data().op == "==" || child->data().op == "!=")) {
                condition = child;
                have_condition = true;
            } else {
                step = child;
                have_step = true;
            }
        }

        const std::string condition_label = new_label();
        const std::string body_label = new_label();
        const std::string step_label = new_label();
        const std::string end_label = new_label();
        emit_jump(function, condition_label);
        emit_label(function, condition_label);
        if (have_condition) {
            const int flag = expr(condition, for_scope, function);
            emit_branch(function, flag, body_label, end_label);
        } else {
            emit_branch(function, constant(1), body_label, end_label);
        }
        emit_label(function, body_label);
        for (const node_it child : kids) {
            if (child->data().kind == node_kind::block) {
                translate_block(child, for_scope, function);
            }
        }
        emit_jump(function, step_label);
        emit_label(function, step_label);
        if (have_step) {
            expr(step, for_scope, function);
        }
        emit_jump(function, condition_label);
        emit_label(function, end_label);
    }

    uint64_t struct_size(const std::string& name) const {
        const auto found = structs_.find(name);
        if (found == structs_.end() || found->second.empty()) {
            return 8;
        }
        const auto& last = found->second.back();
        return last.second + 8;
    }

    uint64_t type_size(const std::optional<frontend::type_t>& type) const {
        if (!type) {
            return 8;
        }
        if (const auto* array =
                std::get_if<std::shared_ptr<frontend::array_type>>(&type->value)) {
            return static_cast<uint64_t>((*array)->size) *
                   type_size((*array)->element);
        }
        if (const auto* named = std::get_if<frontend::named_type>(&type->value)) {
            return struct_size(named->name);
        }
        if (const auto* value = std::get_if<frontend::fundamental_type>(&type->value)) {
            if (*value == frontend::fundamental_type::char_) return 1;
            if (*value == frontend::fundamental_type::i32) return 4;
            if (*value == frontend::fundamental_type::bool_) return 1;
        }
        return 8;
    }

    static bool is_aggregate(const std::optional<frontend::type_t>& type) {
        if (!type) {
            return false;
        }
        return std::holds_alternative<std::shared_ptr<frontend::array_type>>(type->value) ||
               std::holds_alternative<frontend::named_type>(type->value);
    }

    static bool is_char_type(const std::optional<frontend::type_t>& type) {
        return type && std::holds_alternative<frontend::fundamental_type>(type->value) &&
               std::get<frontend::fundamental_type>(type->value) ==
                   frontend::fundamental_type::char_;
    }

    static bool is_i32_type(const std::optional<frontend::type_t>& type) {
        return type && std::holds_alternative<frontend::fundamental_type>(type->value) &&
               std::get<frontend::fundamental_type>(type->value) ==
                   frontend::fundamental_type::i32;
    }

    static bool is_bool_type(const std::optional<frontend::type_t>& type) {
        return type && std::holds_alternative<frontend::fundamental_type>(type->value) &&
               std::get<frontend::fundamental_type>(type->value) ==
                   frontend::fundamental_type::bool_;
    }

    static op_kind load_kind(const std::optional<frontend::type_t>& type) {
        if (is_char_type(type) || is_bool_type(type)) return op_kind::load8;
        if (is_i32_type(type)) return op_kind::load32;
        return op_kind::load64;
    }

    static op_kind store_kind(const std::optional<frontend::type_t>& type) {
        if (is_char_type(type) || is_bool_type(type)) return op_kind::store8;
        if (is_i32_type(type)) return op_kind::store32;
        return op_kind::store64;
    }

    uint64_t element_size(const std::optional<frontend::type_t>& type) const {
        if (type) {
            if (const auto* array =
                    std::get_if<std::shared_ptr<frontend::array_type>>(&type->value)) {
                return type_size((*array)->element);
            }
            if (const auto* pointer =
                    std::get_if<std::shared_ptr<frontend::pointer_type>>(&type->value)) {
                return type_size((*pointer)->pointee);
            }
        }
        return 8;
    }

    int base_pointer(node_it node, scope_t& scope, hir::function_t& function) {
        if (node->data().kind == node_kind::identifier) {
            const int variable = scope.find(node->data().text);
            if (variable < 0) {
                return 0;
            }
            const int result = temp(function);
            if (module_.objects[static_cast<std::size_t>(variable)].storage_size > 0) {
                emit(function, make_op(op_kind::lea, result, variable, -1));
            } else {
                emit(function, make_op(op_kind::mov, result, variable, -1));
            }
            return result;
        }
        if (node->data().kind == node_kind::unary_expr && node->data().op == "*") {
            // *p уже является значением-указателем, повторная загрузка не нужна.
            const auto kids = children(node);
            return kids.empty() ? 0 : expr(kids.front(), scope, function);
        }
        if (node->data().kind == node_kind::index_expr ||
            node->data().kind == node_kind::member_expr) {
            const int address = lvalue(node, scope, function);
            const int result = temp(function);
            emit(function, make_op(op_kind::load64, result, address, -1));
            return result;
        }
        return lvalue(node, scope, function);
    }

    int struct_base(node_it node, scope_t& scope, hir::function_t& function) {
        if (node->data().kind == node_kind::identifier) {
            const int variable = scope.find(node->data().text);
            if (variable < 0) return 0;
            const int result = temp(function);
            if (module_.objects[static_cast<std::size_t>(variable)].storage_size > 0) {
                emit(function, make_op(op_kind::lea, result, variable, -1));
            } else {
                emit(function, make_op(op_kind::mov, result, variable, -1));
            }
            return result;
        }
        if (node->data().kind == node_kind::unary_expr && node->data().op == "*") {
            const auto kids = children(node);
            return kids.empty() ? 0 : expr(kids.front(), scope, function);
        }
        const int address = lvalue(node, scope, function);
        if (!named_type_name(node->data().type).empty()) {
            return address;
        }
        const int result = temp(function);
        emit(function, make_op(op_kind::load64, result, address, -1));
        return result;
    }

    static std::string named_type_name(const std::optional<frontend::type_t>& type) {
        if (!type) {
            return {};
        }
        if (const auto* named =
                std::get_if<frontend::named_type>(&type->value)) {
            return named->name;
        }
        if (const auto* pointer =
                std::get_if<std::shared_ptr<frontend::pointer_type>>(&type->value)) {
            if (const auto* named = std::get_if<frontend::named_type>(
                    &(*pointer)->pointee.value)) {
                return named->name;
            }
        }
        return {};
    }

    int lvalue(node_it node, scope_t& scope, hir::function_t& function) {
        switch (node->data().kind) {
        case node_kind::identifier: {
            const int variable = scope.find(node->data().text);
            const int result = temp(function);
            emit(function, make_op(op_kind::lea, result, variable, -1));
            return result;
        }
        case node_kind::index_expr: {
            const auto kids = children(node);
            if (kids.size() < 2) return 0;
            const int base = base_pointer(kids[0], scope, function);
            const int index = expr(kids[1], scope, function);
            const int result = temp(function);
            hir::operation_t op = make_op(op_kind::elem_ptr, result, base, index);
            op.immediate = element_size(kids[0]->data().type);
            emit(function, op);
            return result;
        }
        case node_kind::member_expr: {
            const auto kids = children(node);
            if (kids.empty()) return 0;
            const int base = struct_base(kids.front(), scope, function);
            const auto struct_name = named_type_name(kids.front()->data().type);
            const auto found = structs_.find(struct_name);
            uint64_t offset = 0;
            if (found != structs_.end()) {
                for (const auto& [name, value] : found->second) {
                    if (name == node->data().text) {
                        offset = value;
                        break;
                    }
                }
            }
            const int result = temp(function);
            hir::operation_t op = make_op(op_kind::field_ptr, result, base, -1);
            op.immediate = offset;
            emit(function, op);
            return result;
        }
        case node_kind::unary_expr:
            if (node->data().op == "*") {
                const auto kids = children(node);
                return kids.empty() ? 0 : expr(kids.front(), scope, function);
            }
            break;
        default:
            break;
        }
        return expr(node, scope, function);
    }

    int expr(node_it node, scope_t& scope, hir::function_t& function) {
        const auto& data = node->data();
        switch (data.kind) {
        case node_kind::int_literal:
        case node_kind::bool_literal:
        case node_kind::char_literal: {
            uint64_t value = 0;
            if (data.kind == node_kind::bool_literal) {
                value = data.text == "true" ? 1 : 0;
            } else if (data.kind == node_kind::char_literal) {
                value = data.text.empty() ? 0 : static_cast<unsigned char>(data.text[0]);
            } else {
                try {
                    value = std::stoull(data.text, nullptr, 0);
                } catch (...) {
                    value = 0;
                }
            }
            const int result = temp(function, data.type);
            emit(function, make_op(op_kind::mov, result, constant(value), -1));
            return result;
        }
        case node_kind::string_literal: {
            const int result = temp(function);
            frontend::type_t pointer;
            frontend::type_t character;
            character.value = frontend::fundamental_type::char_;
            pointer.value = std::make_shared<frontend::pointer_type>(
                frontend::pointer_type{character});
            set_type(result, pointer);
            emit(function, make_op(op_kind::lea, result, string_object(data.text), -1));
            return result;
        }
        case node_kind::identifier: {
            const int variable = scope.find(data.text);
            return variable >= 0 ? variable : 0;
        }
        case node_kind::binary_expr:
            return translate_binary(node, scope, function);
        case node_kind::unary_expr:
            return translate_unary(node, scope, function);
        case node_kind::call_expr:
            return translate_call(node, scope, function);
        case node_kind::index_expr: {
            const int pointer = lvalue(node, scope, function);
            const int result = temp(function, node->data().type);
            emit(function, make_op(load_kind(node->data().type), result, pointer, -1));
            return result;
        }
        case node_kind::member_expr: {
            const int pointer = lvalue(node, scope, function);
            const int result = temp(function, node->data().type);
            emit(function, make_op(load_kind(node->data().type), result, pointer, -1));
            return result;
        }
        default: {
            const int result = temp(function);
            emit(function, make_op(op_kind::mov, result, 0, -1));
            return result;
        }
        }
    }

    int translate_binary(node_it node, scope_t& scope, hir::function_t& function) {
        const auto kids = children(node);
        if (kids.size() < 2) return 0;
        const std::string& op = node->data().op;

        const bool is_assignment_op =
            op == "=" ||
            (op.size() == 2 && op[1] == '=' && op != "==" && op != "!=" &&
             op != "<=" && op != ">=");
        if (is_assignment_op) {
            const int pointer = lvalue(kids[0], scope, function);
            const int rhs = expr(kids[1], scope, function);
            int value = rhs;
            if (op != "=") {
                const int current = temp(function);
                emit(function, make_op(load_kind(kids[0]->data().type), current,
                                       pointer, -1));
                value = temp(function);
                const op_kind kind = arithmetic(op.substr(0, 1));
                emit(function, make_op(kind, value, current, rhs));
            }
            emit(function, make_op(store_kind(kids[0]->data().type), -1, value,
                                   pointer));
            const int result = temp(function, node->data().type);
            emit(function, make_op(op_kind::mov, result, value, -1));
            return result;
        }

        const int lhs = expr(kids[0], scope, function);
        const int rhs = expr(kids[1], scope, function);
        const int result = temp(function, node->data().type);
        const op_kind kind = comparison(op);
        if (kind != op_kind::mov) {
            emit(function, make_op(kind, result, lhs, rhs));
            return result;
        }
        emit(function, make_op(arithmetic(op), result, lhs, rhs));
        return result;
    }

    int translate_unary(node_it node, scope_t& scope, hir::function_t& function) {
        const auto kids = children(node);
        if (kids.empty()) return 0;
        const std::string& op = node->data().op;
        const int result = temp(function, node->data().type);
        if (op == "*") {
            const int pointer = expr(kids.front(), scope, function);
            emit(function, make_op(load_kind(node->data().type), result, pointer, -1));
            return result;
        }
        if (op == "&") {
            const int pointer = lvalue(kids.front(), scope, function);
            emit(function, make_op(op_kind::mov, result, pointer, -1));
            return result;
        }
        const int operand = expr(kids.front(), scope, function);
        if (op == "!") {
            emit(function, make_op(op_kind::cmp_eq, result, operand, constant(0)));
        } else if (op == "~") {
            emit(function, make_op(op_kind::not_, result, operand, -1));
        } else if (op == "-") {
            emit(function, make_op(op_kind::neg, result, operand, -1));
        } else {
            emit(function, make_op(op_kind::mov, result, operand, -1));
        }
        return result;
    }

    int translate_call(node_it node, scope_t& scope, hir::function_t& function) {
        const auto kids = children(node);
        if (kids.empty()) return 0;
        for (std::size_t i = 1; i < kids.size() && i < 16; ++i) {
            const int value = expr(kids[i], scope, function);
            emit(function, make_op(op_kind::mov, static_cast<int>(i - 1), value, -1));
        }
        const node_it callee = kids.front();
        hir::operation_t call;
        if (callee->data().kind == node_kind::identifier) {
            call.kind = op_kind::call;
            call.text = builtin(callee->data().text);
        } else {
            call.kind = op_kind::call_ptr;
            call.first = expr(callee, scope, function);
        }
        emit(function, call);
        const int result = temp(function, node->data().type);
        emit(function, make_op(op_kind::mov, result, 0, -1));
        return result;
    }

    static op_kind comparison(const std::string& op) {
        if (op == "==") return op_kind::cmp_eq;
        if (op == "!=") return op_kind::cmp_ne;
        if (op == "<")  return op_kind::cmp_lt;
        if (op == "<=") return op_kind::cmp_le;
        if (op == ">")  return op_kind::cmp_gt;
        if (op == ">=") return op_kind::cmp_ge;
        return op_kind::mov;
    }

    static op_kind arithmetic(const std::string& op) {
        if (op == "+") return op_kind::add;
        if (op == "-") return op_kind::sub;
        if (op == "*") return op_kind::mul;
        if (op == "/") return op_kind::div_;
        if (op == "%") return op_kind::mod;
        if (op == "&") return op_kind::and_;
        if (op == "|") return op_kind::or_;
        if (op == "^") return op_kind::xor_;
        if (op == "<<") return op_kind::shl;
        if (op == ">>") return op_kind::shr;
        if (op == "&&") return op_kind::and_;
        if (op == "||") return op_kind::or_;
        return op_kind::mov;
    }

    frontend::ast_t& ast_;
    hir::module_t& module_;
    std::unordered_map<std::string, int> functions_;
    std::unordered_map<std::string, std::vector<std::pair<std::string, uint64_t>>> structs_;
    std::unordered_map<uint64_t, int> constants_;
    int temp_counter_ = 0;
    int label_counter_ = 0;
    int string_counter_ = 0;
};

} // namespace

bool translate_ast_to_hir(frontend::ast_t& ast, hir::module_t& module) {
    translator_t translator(ast, module);
    return translator.run();
}

} // namespace backend
