#pragma once

#include <cstddef>
#include <string>

namespace frontend {

enum class token_kind : unsigned short {
    end_of_file,

    identifier,
    int_literal,
    char_literal,
    string_literal,

    kw_i32,
    kw_bool,
    kw_char,
    kw_ptr,       // ptr$
    kw_array,     // array$
    kw_struct,
    kw_if,
    kw_elif,
    kw_else,
    kw_while,
    kw_for,
    kw_break,
    kw_continue,
    kw_return,
    kw_true,
    kw_false,
    kw_null,

    op_plus,
    op_minus,
    op_star,
    op_slash,
    op_percent,
    op_amp,
    op_pipe,
    op_caret,
    op_tilde,
    op_shl,
    op_shr,
    op_eq,
    op_ne,
    op_lt,
    op_le,
    op_gt,
    op_ge,
    op_and,       // &&
    op_or,        // ||
    op_not,       // !
    op_assign,
    op_plus_assign,
    op_minus_assign,
    op_mul_assign,
    op_div_assign,
    op_mod_assign,
    op_and_assign,
    op_or_assign,
    op_xor_assign,
    op_shl_assign,
    op_shr_assign,
    op_arrow,     // ->
    op_dot,

    lparen,
    rparen,
    lbrace,
    rbrace,
    lbracket,
    rbracket,
    comma,
    semicolon
};

// Позиция в исходном файле (нумерация с единицы).
struct source_pos {
    std::size_t line = 1;
    std::size_t column = 1;
};

struct token_t {
    token_kind kind = token_kind::end_of_file;
    std::string text;
    source_pos pos;
};

} // frontend
