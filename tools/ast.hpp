#pragma once

#include "token.hpp"
#include "tree.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace frontend {

enum class node_kind : unsigned short {
    unknown,
    translation_unit,
    struct_decl,
    function_decl,
    parameter_decl,
    field_decl,
    var_decl,
    block,
    if_stmt,
    elif_stmt,
    else_stmt,
    while_stmt,
    for_stmt,
    break_stmt,
    continue_stmt,
    return_stmt,
    expr_stmt,
    binary_expr,
    unary_expr,
    call_expr,
    index_expr,
    member_expr,
    identifier,
    int_literal,
    bool_literal,
    char_literal,
    string_literal
};

enum class fundamental_type : unsigned char { i32, bool_, char_, void_ };

struct pointer_type;
struct array_type;

struct named_type {
    std::string name;
};

struct type_t {
    std::variant<fundamental_type,
                 std::shared_ptr<pointer_type>,
                 std::shared_ptr<array_type>,
                 named_type> value;
};

struct pointer_type {
    type_t pointee;
};

struct array_type {
    type_t element;
    std::size_t size = 0;
};

// Узел AST 

struct ast_node_t {
    node_kind kind = node_kind::unknown;
    std::string text;                  // имя, литерал или подпись узла
    std::string op;                    // оператор выражения / вид доступа (. или ->)
    std::optional<type_t> type;        // тип выражения или объявления, если известен
    source_pos pos;                    // начало соответствующего токена
};

using ast_t = tree::tree_t<ast_node_t, void>;

} // frontend
