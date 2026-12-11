#include "verify.hpp"

#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace backend {
namespace {

bool fundamental(const frontend::type_t& type, frontend::fundamental_type expected) {
    const auto* value = std::get_if<frontend::fundamental_type>(&type.value);
    return value != nullptr && *value == expected;
}

bool numeric(const frontend::type_t& type) {
    return fundamental(type, frontend::fundamental_type::i32) ||
           fundamental(type, frontend::fundamental_type::char_);
}

bool boolean(const frontend::type_t& type) {
    return fundamental(type, frontend::fundamental_type::bool_);
}

bool pointer(const frontend::type_t& type) {
    return std::holds_alternative<std::shared_ptr<frontend::pointer_type>>(type.value);
}

bool array(const frontend::type_t& type) {
    return std::holds_alternative<std::shared_ptr<frontend::array_type>>(type.value);
}

const frontend::type_t* inner(const frontend::type_t& type) {
    if (const auto* value =
            std::get_if<std::shared_ptr<frontend::pointer_type>>(&type.value)) {
        return &(*value)->pointee;
    }
    if (const auto* value =
            std::get_if<std::shared_ptr<frontend::array_type>>(&type.value)) {
        return &(*value)->element;
    }
    return nullptr;
}

bool same(const frontend::type_t& a, const frontend::type_t& b) {
    if (a.value.index() != b.value.index()) {
        return false;
    }
    if (const auto* value = std::get_if<frontend::fundamental_type>(&a.value)) {
        return *value == *std::get_if<frontend::fundamental_type>(&b.value);
    }
    if (const auto* name = std::get_if<frontend::named_type>(&a.value)) {
        return name->name == std::get_if<frontend::named_type>(&b.value)->name;
    }
    const frontend::type_t* a_inner = inner(a);
    const frontend::type_t* b_inner = inner(b);
    return a_inner != nullptr && b_inner != nullptr && same(*a_inner, *b_inner);
}

bool is_null(const frontend::type_t& type) {
    const auto* name = std::get_if<frontend::named_type>(&type.value);
    return name != nullptr && name->name == "$null";
}

bool compatible(const frontend::type_t& a, const frontend::type_t& b) {
    if (numeric(a) && numeric(b)) {
        return true;
    }
    if (is_null(a) && pointer(b)) {
        return true;
    }
    if (is_null(b) && pointer(a)) {
        return true;
    }
    return same(a, b);
}

bool integer_or_bool(const frontend::type_t& type) {
    return numeric(type) || boolean(type);
}

class verifier_t {
public:
    explicit verifier_t(const hir::module_t& module) : module_(module) {}

    std::vector<ir_diagnostic_t> run() {
        for (const auto& function : module_.functions) {
            verify_function(function);
        }
        return diagnostics_;
    }

private:
    const hir::object_t* object(int id) const {
        if (id < 0 || static_cast<std::size_t>(id) >= module_.objects.size()) {
            return nullptr;
        }
        return &module_.objects[static_cast<std::size_t>(id)];
    }

    void report(const hir::function_t& function, int index,
                const std::string& message) {
        diagnostics_.push_back({function.name, index, message});
    }

    const frontend::type_t* known_type(int id) const {
        const hir::object_t* value = object(id);
        return value != nullptr && value->typed ? &value->type : nullptr;
    }

    void require_numeric(const hir::function_t& function, int index, int id,
                         const char* what) {
        const frontend::type_t* type = known_type(id);
        if (type != nullptr && !numeric(*type)) {
            report(function, index, std::string(what) + " requires a numeric operand");
        }
    }

    void verify_operands_exist(const hir::function_t& function, int index) {
        const auto& op = function.operations[static_cast<std::size_t>(index)];
        for (int id : {op.first, op.second}) {
            if (id < 0) {
                continue;
            }
            if (object(id) == nullptr) {
                report(function, index, "operand refers to a nonexistent object");
            }
        }
        for (int id : op.args) {
            if (object(id) == nullptr) {
                report(function, index, "argument refers to a nonexistent object");
            }
        }
    }

    void verify_types(const hir::function_t& function, int index) {
        using hir::op_kind;
        const auto& op = function.operations[static_cast<std::size_t>(index)];

        switch (op.kind) {
        case op_kind::add:
        case op_kind::sub:
        case op_kind::mul:
        case op_kind::div_:
        case op_kind::mod:
        case op_kind::shl:
        case op_kind::shr:
            require_numeric(function, index, op.first, "arithmetic operation");
            require_numeric(function, index, op.second, "arithmetic operation");
            break;
        case op_kind::and_:
        case op_kind::or_:
        case op_kind::xor_: {
            const frontend::type_t* first = known_type(op.first);
            const frontend::type_t* second = known_type(op.second);
            if (first != nullptr && !integer_or_bool(*first)) {
                report(function, index, "bitwise operation requires integer or bool operand");
            }
            if (second != nullptr && !integer_or_bool(*second)) {
                report(function, index, "bitwise operation requires integer or bool operand");
            }
            break;
        }
        case op_kind::neg:
        case op_kind::not_:
            require_numeric(function, index, op.first, "bitwise operation");
            break;
        case op_kind::cmp_eq:
        case op_kind::cmp_ne:
        case op_kind::cmp_lt:
        case op_kind::cmp_le:
        case op_kind::cmp_gt:
        case op_kind::cmp_ge: {
            const frontend::type_t* a = known_type(op.first);
            const frontend::type_t* b = known_type(op.second);
            if (a != nullptr && b != nullptr && !compatible(*a, *b)) {
                report(function, index, "incompatible operand types in comparison");
            }
            const frontend::type_t* result = known_type(op.dst);
            if (result != nullptr && !boolean(*result)) {
                report(function, index, "comparison result must be bool");
            }
            break;
        }
        case op_kind::br: {
            const frontend::type_t* flag = known_type(op.first);
            if (flag != nullptr && !boolean(*flag)) {
                report(function, index, "branch condition must be bool");
            }
            if (op.text.empty() || op.text2.empty()) {
                report(function, index, "branch requires two labels");
            }
            break;
        }
        case op_kind::load8:
        case op_kind::load32:
        case op_kind::load64: {
            const frontend::type_t* base = known_type(op.first);
            if (base != nullptr && !pointer(*base) && !array(*base)) {
                report(function, index, "load requires a pointer or array base");
            }
            break;
        }
        case op_kind::store8:
        case op_kind::store32:
        case op_kind::store64: {
            const frontend::type_t* base = known_type(op.second);
            const frontend::type_t* value = known_type(op.first);
            if (base == nullptr || value == nullptr) {
                break;
            }
            const frontend::type_t* target = inner(*base);
            if (target == nullptr) {
                report(function, index, "store requires an address operand");
            } else if (!compatible(*target, *value)) {
                report(function, index, "stored value type does not match target");
            }
            break;
        }
        case op_kind::lea:
        case op_kind::lea_fn: {
            const frontend::type_t* result = known_type(op.dst);
            if (result != nullptr && !pointer(*result)) {
                report(function, index, "address operation must produce a pointer");
            }
            break;
        }
        case op_kind::call_ptr: {
            const frontend::type_t* target = known_type(op.first);
            if (target != nullptr && !pointer(*target)) {
                report(function, index, "indirect call requires a function pointer");
            }
            break;
        }
        default:
            break;
        }
    }

    void verify_function(const hir::function_t& function) {
        std::unordered_set<int> defined;
        for (int parameter : function.parameters) {
            defined.insert(parameter);
        }
        for (std::size_t i = 0; i < function.operations.size(); ++i) {
            const auto& op = function.operations[i];
            const int index = static_cast<int>(i);
            verify_operands_exist(function, index);
            verify_types(function, index);

            for (int id : {op.first, op.second}) {
                const hir::object_t* value = object(id);
                if (value != nullptr && value->kind == hir::object_t::storage::local &&
                    !value->name.empty() && value->name[0] == 't' &&
                    defined.find(id) == defined.end()) {
                    report(function, index, "temporary " + value->name +
                                                " is used before its definition");
                }
            }
            if (op.dst >= 0) {
                defined.insert(op.dst);
            }
        }
    }

    const hir::module_t& module_;
    std::vector<ir_diagnostic_t> diagnostics_;
};

} // namespace

std::vector<ir_diagnostic_t> verify_hir(const hir::module_t& module) {
    return verifier_t(module).run();
}

} // namespace backend
