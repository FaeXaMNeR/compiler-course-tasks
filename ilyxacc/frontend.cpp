#include "ast.hpp"
#include "token.hpp"
#include "ast_to_hir.hpp"
#include "c_emitter.hpp"
#include "optimize.hpp"
#include "verify.hpp"
#include "cfg.hpp"
#include "lower.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ilyxacc {

struct diagnostic_t {
    frontend::source_pos pos;
    std::string message;
};

inline std::string format_diagnostic(const std::string& file, const diagnostic_t& d) {
    return file + ":" + std::to_string(d.pos.line) + ":" +
           std::to_string(d.pos.column) + ": error: " + d.message;
}

inline const char* token_name(frontend::token_kind kind) {
    using frontend::token_kind;
    switch (kind) {
    case token_kind::end_of_file: return "end of file";
    case token_kind::identifier: return "identifier";
    case token_kind::int_literal: return "int literal";
    case token_kind::char_literal: return "char literal";
    case token_kind::string_literal: return "string literal";
    case token_kind::kw_i32: return "i32";
    case token_kind::kw_bool: return "bool";
    case token_kind::kw_char: return "char";
    case token_kind::kw_ptr: return "ptr$";
    case token_kind::kw_array: return "array$";
    case token_kind::kw_struct: return "struct";
    case token_kind::kw_if: return "if";
    case token_kind::kw_elif: return "elif";
    case token_kind::kw_else: return "else";
    case token_kind::kw_while: return "while";
    case token_kind::kw_for: return "for";
    case token_kind::kw_break: return "break";
    case token_kind::kw_continue: return "continue";
    case token_kind::kw_return: return "return";
    case token_kind::kw_true: return "true";
    case token_kind::kw_false: return "false";
    case token_kind::kw_null: return "null";
    case token_kind::op_plus: return "+";
    case token_kind::op_minus: return "-";
    case token_kind::op_star: return "*";
    case token_kind::op_slash: return "/";
    case token_kind::op_percent: return "%";
    case token_kind::op_amp: return "&";
    case token_kind::op_pipe: return "|";
    case token_kind::op_caret: return "^";
    case token_kind::op_tilde: return "~";
    case token_kind::op_shl: return "<<";
    case token_kind::op_shr: return ">>";
    case token_kind::op_eq: return "==";
    case token_kind::op_ne: return "!=";
    case token_kind::op_lt: return "<";
    case token_kind::op_le: return "<=";
    case token_kind::op_gt: return ">";
    case token_kind::op_ge: return ">=";
    case token_kind::op_and: return "&&";
    case token_kind::op_or: return "||";
    case token_kind::op_not: return "!";
    case token_kind::op_assign: return "=";
    case token_kind::op_plus_assign: return "+=";
    case token_kind::op_minus_assign: return "-=";
    case token_kind::op_mul_assign: return "*=";
    case token_kind::op_div_assign: return "/=";
    case token_kind::op_mod_assign: return "%=";
    case token_kind::op_and_assign: return "&=";
    case token_kind::op_or_assign: return "|=";
    case token_kind::op_xor_assign: return "^=";
    case token_kind::op_shl_assign: return "<<=";
    case token_kind::op_shr_assign: return ">>=";
    case token_kind::op_arrow: return "->";
    case token_kind::op_dot: return ".";
    case token_kind::lparen: return "(";
    case token_kind::rparen: return ")";
    case token_kind::lbrace: return "{";
    case token_kind::rbrace: return "}";
    case token_kind::lbracket: return "[";
    case token_kind::rbracket: return "]";
    case token_kind::comma: return ",";
    case token_kind::semicolon: return ";";
    }
    return "<unknown>";
}

class lexer_t {
public:
    using token_kind = frontend::token_kind;

    lexer_t(std::string source, std::string file)
        : source_(std::move(source)), file_(std::move(file)) {}

    std::vector<frontend::token_t> tokenize() {
        tokens_.clear();
        errors_.clear();
        index_ = 0;
        line_ = 1;
        column_ = 1;

        while (index_ < source_.size()) {
            const char c = source_[index_];
            if (c == '\n') {
                advance();
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                advance();
            } else if (c == '/' && peek(1) == '/') {
                skip_line_comment();
            } else if (c == '/' && peek(1) == '*') {
                skip_block_comment();
            } else if (static_cast<unsigned char>(c) >= 128) {
                skip_non_ascii_run();
            } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                lex_identifier();
            } else if (std::isdigit(static_cast<unsigned char>(c))) {
                lex_number();
            } else if (c == '"') {
                lex_quoted('"', token_kind::string_literal,
                           "unterminated string literal");
            } else if (c == '\'') {
                lex_quoted('\'', token_kind::char_literal,
                           "unterminated char literal");
            } else if (!lex_operator()) {
                report(std::string("unexpected character '") + c + "'");
                advance();
            }
        }

        tokens_.push_back({token_kind::end_of_file, "", current_pos()});
        return tokens_;
    }

    const std::vector<diagnostic_t>& errors() const { return errors_; }
    const std::string& file() const { return file_; }

private:
    char peek(std::size_t offset = 0) const {
        const std::size_t at = index_ + offset;
        return at < source_.size() ? source_[at] : '\0';
    }

    frontend::source_pos current_pos() const { return {line_, column_}; }

    void advance() {
        if (index_ >= source_.size()) {
            return;
        }
        if (source_[index_] == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
        ++index_;
    }

    void report(const std::string& message) {
        errors_.push_back({current_pos(), message});
    }

    void emit(token_kind kind, const std::string& text,
              frontend::source_pos start) {
        tokens_.push_back({kind, text, start});
    }

    void skip_line_comment() {
        while (index_ < source_.size() && source_[index_] != '\n') {
            advance();
        }
    }

    void skip_block_comment() {
        const auto start = current_pos();
        advance(); // '/'
        advance(); // '*'
        while (index_ < source_.size()) {
            if (source_[index_] == '*' && peek(1) == '/') {
                advance();
                advance();
                return;
            }
            advance();
        }
        errors_.push_back({start, "unterminated block comment"});
    }

    // Одна ошибка на весь не-ASCII фрагмент
    void skip_non_ascii_run() {
        const auto start = current_pos();
        while (index_ < source_.size() &&
               static_cast<unsigned char>(source_[index_]) >= 128) {
            advance();
        }
        errors_.push_back({start, "non-ASCII character is not allowed in identifiers"});
    }

    void lex_identifier() {
        const auto start = current_pos();
        std::string text;
        while (index_ < source_.size()) {
            const char c = source_[index_];
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) {
                break;
            }
            text += c;
            advance();
        }
        if ((text == "ptr" || text == "array") && peek() == '$') {
            advance();
            emit(text == "ptr" ? token_kind::kw_ptr : token_kind::kw_array,
                 text + "$", start);
            return;
        }
        static const std::unordered_map<std::string, token_kind> keywords = {
            {"i32", token_kind::kw_i32},       {"bool", token_kind::kw_bool},
            {"char", token_kind::kw_char},     {"struct", token_kind::kw_struct},
            {"if", token_kind::kw_if},         {"elif", token_kind::kw_elif},
            {"else", token_kind::kw_else},     {"while", token_kind::kw_while},
            {"for", token_kind::kw_for},       {"break", token_kind::kw_break},
            {"continue", token_kind::kw_continue},
            {"return", token_kind::kw_return}, {"true", token_kind::kw_true},
            {"false", token_kind::kw_false},   {"null", token_kind::kw_null},
        };
        const auto it = keywords.find(text);
        emit(it == keywords.end() ? token_kind::identifier : it->second,
             text, start);
    }

    void lex_number() {
        const auto start = current_pos();
        if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
            advance(); // 0
            advance(); // x
            std::string digits;
            while (index_ < source_.size() &&
                   std::isxdigit(static_cast<unsigned char>(source_[index_]))) {
                digits += source_[index_];
                advance();
            }
            if (digits.empty()) {
                report("hexadecimal literal has no digits");
                emit(token_kind::int_literal, "0", start);
            } else {
                emit(token_kind::int_literal, "0x" + digits, start);
            }
            return;
        }
        std::string digits;
        while (index_ < source_.size() &&
               std::isdigit(static_cast<unsigned char>(source_[index_]))) {
            digits += source_[index_];
            advance();
        }
        emit(token_kind::int_literal, digits, start);
    }

    void lex_quoted(char quote, token_kind kind, const char* unterminated) {
        const auto start = current_pos();
        advance(); // открывающая кавычка
        std::string value;
        bool closed = false;
        while (index_ < source_.size()) {
            const char c = source_[index_];
            if (c == quote) {
                advance();
                closed = true;
                break;
            }
            if (c == '\n') {
                break; // перевод строки обработает основной цикл
            }
            if (c == '\\') {
                advance();
                if (index_ >= source_.size() || source_[index_] == '\n') {
                    break;
                }
                const char escaped = source_[index_];
                switch (escaped) {
                case 'n':  value += '\n'; break;
                case 't':  value += '\t'; break;
                case '\\': value += '\\'; break;
                case '\'': value += '\''; break;
                case '"':  value += '"';  break;
                default:
                    report(std::string("unknown escape sequence '\\") + escaped + "'");
                    value += escaped;
                    break;
                }
                advance();
                continue;
            }
            value += c;
            advance();
        }
        if (!closed) {
            errors_.push_back({start, unterminated});
        }
        emit(kind, value, start);
    }

    bool lex_operator() {
        static const std::vector<std::pair<std::string, token_kind>> operators = {
            {"<<=", token_kind::op_shl_assign},
            {">>=", token_kind::op_shr_assign},
            {"+=", token_kind::op_plus_assign},
            {"-=", token_kind::op_minus_assign},
            {"*=", token_kind::op_mul_assign},
            {"/=", token_kind::op_div_assign},
            {"%=", token_kind::op_mod_assign},
            {"&=", token_kind::op_and_assign},
            {"|=", token_kind::op_or_assign},
            {"^=", token_kind::op_xor_assign},
            {"==", token_kind::op_eq},
            {"!=", token_kind::op_ne},
            {"<=", token_kind::op_le},
            {">=", token_kind::op_ge},
            {"&&", token_kind::op_and},
            {"||", token_kind::op_or},
            {"<<", token_kind::op_shl},
            {">>", token_kind::op_shr},
            {"->", token_kind::op_arrow},
            {"+", token_kind::op_plus},
            {"-", token_kind::op_minus},
            {"*", token_kind::op_star},
            {"/", token_kind::op_slash},
            {"%", token_kind::op_percent},
            {"&", token_kind::op_amp},
            {"|", token_kind::op_pipe},
            {"^", token_kind::op_caret},
            {"~", token_kind::op_tilde},
            {"<", token_kind::op_lt},
            {">", token_kind::op_gt},
            {"!", token_kind::op_not},
            {"=", token_kind::op_assign},
            {".", token_kind::op_dot},
            {"(", token_kind::lparen},
            {")", token_kind::rparen},
            {"{", token_kind::lbrace},
            {"}", token_kind::rbrace},
            {"[", token_kind::lbracket},
            {"]", token_kind::rbracket},
            {",", token_kind::comma},
            {";", token_kind::semicolon},
        };
        const auto start = current_pos();
        for (const auto& [spelling, kind] : operators) {
            bool matches = true;
            for (std::size_t i = 0; i < spelling.size(); ++i) {
                if (peek(i) != spelling[i]) {
                    matches = false;
                    break;
                }
            }
            if (matches) {
                for (std::size_t i = 0; i < spelling.size(); ++i) {
                    advance();
                }
                emit(kind, spelling, start);
                return true;
            }
        }
        return false;
    }

    std::string source_;
    std::string file_;
    std::size_t index_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
    std::vector<frontend::token_t> tokens_;
    std::vector<diagnostic_t> errors_;
};

} // namespace ilyxacc

namespace {

using frontend::node_kind;
using frontend::token_kind;
using node_it = frontend::ast_t::node_iterator;

const char* node_name(node_kind kind) {
    switch (kind) {
    case node_kind::translation_unit: return "translation_unit";
    case node_kind::struct_decl: return "struct_decl";
    case node_kind::function_decl: return "function_decl";
    case node_kind::parameter_decl: return "parameter_decl";
    case node_kind::field_decl: return "field_decl";
    case node_kind::var_decl: return "var_decl";
    case node_kind::block: return "block";
    case node_kind::if_stmt: return "if";
    case node_kind::elif_stmt: return "elif";
    case node_kind::else_stmt: return "else";
    case node_kind::while_stmt: return "while";
    case node_kind::for_stmt: return "for";
    case node_kind::break_stmt: return "break";
    case node_kind::continue_stmt: return "continue";
    case node_kind::return_stmt: return "return";
    case node_kind::expr_stmt: return "expr_stmt";
    case node_kind::binary_expr: return "binary_expr";
    case node_kind::unary_expr: return "unary_expr";
    case node_kind::call_expr: return "call";
    case node_kind::index_expr: return "index";
    case node_kind::member_expr: return "member";
    case node_kind::identifier: return "identifier";
    case node_kind::int_literal: return "int_literal";
    case node_kind::bool_literal: return "bool_literal";
    case node_kind::char_literal: return "char_literal";
    case node_kind::string_literal: return "string_literal";
    case node_kind::unknown: return "error";
    }
    return "<unknown>";
}

bool contains(token_kind kind, std::initializer_list<token_kind> kinds) {
    for (token_kind candidate : kinds) {
        if (kind == candidate) {
            return true;
        }
    }
    return false;
}

class parser_t {
public:
    parser_t(const std::vector<frontend::token_t>& tokens, frontend::ast_t& ast,
             std::vector<ilyxacc::diagnostic_t>& errors)
        : tokens_(tokens), ast_(ast), errors_(errors) {}

    void parse_unit() {
        root_ = make_root(node_kind::translation_unit, "", current().pos);
        while (kind() != token_kind::end_of_file) {
            if (kind() == token_kind::rbrace) {
                report("unexpected '}'");
                advance();
                continue;
            }
            if (kind() == token_kind::kw_struct) {
                parse_struct(root_);
            } else {
                parse_function(root_);
            }
        }
    }

    frontend::ast_t::node_iterator root() const { return root_; }

private:
    const frontend::token_t& current() const { return tokens_[index_]; }
    token_kind kind() const { return current().kind; }

    void advance() {
        if (index_ + 1 < tokens_.size()) {
            ++index_;
        }
    }

    void report(const std::string& message) {
        errors_.push_back({current().pos, message});
    }

    bool accept(token_kind expected) {
        if (kind() == expected) {
            advance();
            return true;
        }
        return false;
    }

    bool expect(token_kind expected, const char* what) {
        if (accept(expected)) {
            return true;
        }
        report(std::string("expected ") + what + ", got " + ilyxacc::token_name(kind()));
        return false;
    }

    node_it make_root(node_kind kind, const std::string& text,
                      frontend::source_pos pos,
                      std::optional<frontend::type_t> type = std::nullopt) {
        return ast_.create_node(frontend::ast_node_t{kind, text, "", type, pos});
    }

    node_it add_child(node_it parent, node_kind kind, const std::string& text,
                      frontend::source_pos pos, const std::string& op = "",
                      std::optional<frontend::type_t> type = std::nullopt) {
        return ast_.add_child(parent,
                              frontend::ast_node_t{kind, text, op, type, pos});
    }

    // Переприкрепление уже созданного поддерева к другому родителю.
    void attach(node_it child, node_it parent) {
        if (!child->in_edges().empty()) {
            ast_.set_predecessor(*child->in_edges().begin(), parent);
        }
    }

    void skip_to(token_kind first, token_kind second = token_kind::end_of_file) {
        while (kind() != first && kind() != second &&
               kind() != token_kind::end_of_file) {
            advance();
        }
        if (kind() == first) {
            advance();
        }
    }

    void skip_to_rparen() {
        while (kind() != token_kind::rparen && kind() != token_kind::lbrace &&
               kind() != token_kind::end_of_file) {
            advance();
        }
        if (kind() == token_kind::rparen) {
            advance();
        }
    }

    bool is_type_start() const {
        switch (kind()) {
        case token_kind::kw_i32:
        case token_kind::kw_bool:
        case token_kind::kw_char:
        case token_kind::kw_ptr:
        case token_kind::kw_array:
            return true;
        case token_kind::identifier:
            return tokens_[index_ + 1].kind == token_kind::identifier;
        default:
            return false;
        }
    }

    bool is_type_operand() const {
        return contains(kind(), {token_kind::kw_i32, token_kind::kw_bool,
                                 token_kind::kw_char, token_kind::kw_ptr,
                                 token_kind::kw_array, token_kind::identifier});
    }

    static frontend::type_t fundamental(frontend::fundamental_type kind) {
        frontend::type_t result;
        result.value = kind;
        return result;
    }

    std::size_t parse_size(const std::string& text) const {
        try {
            return static_cast<std::size_t>(std::stoul(text, nullptr, 0));
        } catch (...) {
            return 0;
        }
    }

    std::optional<frontend::type_t> parse_type() {
        using frontend::type_t;
        const auto start = current().pos;
        switch (kind()) {
        case token_kind::kw_i32:
            advance();
            return fundamental(frontend::fundamental_type::i32);
        case token_kind::kw_bool:
            advance();
            return fundamental(frontend::fundamental_type::bool_);
        case token_kind::kw_char:
            advance();
            return fundamental(frontend::fundamental_type::char_);
        case token_kind::kw_ptr: {
            advance();
            if (!is_type_operand()) {
                errors_.push_back({start, "ptr$ without underlying type"});
                return std::nullopt;
            }
            auto inner = parse_type();
            if (!inner) {
                return std::nullopt;
            }
            type_t result;
            result.value = std::make_shared<frontend::pointer_type>(
                frontend::pointer_type{*inner});
            return result;
        }
        case token_kind::kw_array: {
            advance();
            if (!is_type_operand()) {
                errors_.push_back({start, "array$ without element type"});
                return std::nullopt;
            }
            auto inner = parse_type();
            if (!inner) {
                return std::nullopt;
            }
            std::size_t size = 0;
            if (accept(token_kind::lbracket)) {
                if (kind() == token_kind::int_literal) {
                    size = parse_size(current().text);
                    advance();
                } else {
                    report("expected array size");
                }
                expect(token_kind::rbracket, "']'");
            } else {
                report("expected '[' after array$ type");
            }
            type_t result;
            result.value = std::make_shared<frontend::array_type>(
                frontend::array_type{*inner, size});
            return result;
        }
        case token_kind::identifier: {
            const std::string name = current().text;
            advance();
            type_t result;
            result.value = frontend::named_type{name};
            return result;
        }
        default:
            report(std::string("expected type, got ") + ilyxacc::token_name(kind()));
            return std::nullopt;
        }
    }

    // --- Объявления ---------------------------------------------------------

    void parse_struct(node_it parent) {
        const auto start = current().pos;
        advance(); // struct
        std::string name;
        if (kind() == token_kind::identifier) {
            name = current().text;
            advance();
        } else {
            report("expected structure name");
        }
        const node_it decl = add_child(parent, node_kind::struct_decl, name, start);
        if (!accept(token_kind::lbrace)) {
            report("expected '{' after structure name");
        }
        while (kind() != token_kind::rbrace && kind() != token_kind::end_of_file) {
            if (!is_type_start()) {
                report("expected field declaration");
                skip_to(token_kind::semicolon, token_kind::rbrace);
                continue;
            }
            const auto type = parse_type();
            std::string field;
            if (kind() == token_kind::identifier) {
                field = current().text;
                advance();
            } else {
                report("expected field name");
                skip_to(token_kind::semicolon, token_kind::rbrace);
                continue;
            }
            add_child(decl, node_kind::field_decl, field, current().pos, "", type);
            if (!accept(token_kind::semicolon)) {
                report("expected ';' after field declaration");
            }
        }
        if (!accept(token_kind::rbrace)) {
            report("expected '}' after structure body");
        }
        accept(token_kind::semicolon);
    }

    void parse_function(node_it parent) {
        const auto start = current().pos;
        std::optional<frontend::type_t> result_type;
        std::string name;
        if (!is_type_start() && kind() == token_kind::identifier) {
            report("expected return type before function name");
            name = current().text;
            advance();
        } else {
            result_type = parse_type();
            if (kind() == token_kind::identifier) {
                name = current().text;
                advance();
            } else {
                report("expected function name");
                skip_to(token_kind::semicolon, token_kind::rbrace);
                return;
            }
        }
        const node_it function =
            add_child(parent, node_kind::function_decl, name, start, "", result_type);

        if (!accept(token_kind::lparen)) {
            report("expected '(' after function name");
        }
        while (kind() != token_kind::rparen && kind() != token_kind::end_of_file) {
            if (!is_type_start()) {
                report("expected parameter type");
                skip_to(token_kind::rparen, token_kind::semicolon);
                break;
            }
            const auto type = parse_type();
            std::string parameter;
            if (kind() == token_kind::identifier) {
                parameter = current().text;
                advance();
            } else {
                report("expected parameter name");
            }
            add_child(function, node_kind::parameter_decl, parameter,
                      current().pos, "", type);
            if (accept(token_kind::comma)) {
                continue;
            }
            if (kind() == token_kind::rparen) {
                break;
            }
            if (is_type_start()) {
                report("expected ',' between parameters");
                continue;
            }
            break;
        }
        if (!accept(token_kind::rparen)) {
            report("expected ')' after parameters");
        }
        parse_block(function, 0);
    }

    // --- Операторы ----------------------------------------------------------

    node_it parse_block(node_it parent, int loop_depth) {
        const auto start = current().pos;
        if (!accept(token_kind::lbrace)) {
            report("expected '{' before block");
            return add_child(parent, node_kind::block, "", start);
        }
        const node_it block = add_child(parent, node_kind::block, "", start);
        while (kind() != token_kind::rbrace && kind() != token_kind::end_of_file) {
            parse_statement(block, loop_depth);
        }
        if (!accept(token_kind::rbrace)) {
            report("expected '}' at end of block");
        }
        return block;
    }

    void parse_statement(node_it parent, int loop_depth) {
        switch (kind()) {
        case token_kind::lbrace:
            parse_block(parent, loop_depth);
            return;
        case token_kind::kw_if:
            parse_if(parent, loop_depth);
            return;
        case token_kind::kw_while:
            parse_while(parent, loop_depth);
            return;
        case token_kind::kw_for:
            parse_for(parent, loop_depth);
            return;
        case token_kind::kw_break: {
            const auto start = current().pos;
            if (loop_depth == 0) {
                report("break outside loop");
            }
            advance();
            expect(token_kind::semicolon, "';'");
            add_child(parent, node_kind::break_stmt, "", start);
            return;
        }
        case token_kind::kw_continue: {
            const auto start = current().pos;
            if (loop_depth == 0) {
                report("continue outside loop");
            }
            advance();
            expect(token_kind::semicolon, "';'");
            add_child(parent, node_kind::continue_stmt, "", start);
            return;
        }
        case token_kind::kw_return: {
            const auto start = current().pos;
            advance();
            const node_it statement = add_child(parent, node_kind::return_stmt, "", start);
            if (kind() != token_kind::semicolon && kind() != token_kind::rbrace &&
                kind() != token_kind::end_of_file) {
                parse_expression(statement);
            }
            expect(token_kind::semicolon, "';'");
            return;
        }
        case token_kind::kw_elif:
        case token_kind::kw_else: {
            const auto start = current().pos;
            const node_kind node_type = kind() == token_kind::kw_elif
                                            ? node_kind::elif_stmt
                                            : node_kind::else_stmt;
            report(std::string(ilyxacc::token_name(kind())) + " without if");
            advance();
            const node_it statement = add_child(parent, node_type, "", start);
            if (kind() == token_kind::lparen) {
                skip_to_rparen();
            }
            parse_block(statement, loop_depth);
            return;
        }
        default:
            if (is_type_start()) {
                parse_declaration(parent);
            } else {
                parse_expression_statement(parent);
            }
            return;
        }
    }

    void parse_declaration(node_it parent, bool consume_semicolon = true) {
        const auto start = current().pos;
        const auto type = parse_type();
        if (!type) {
            skip_to(token_kind::semicolon, token_kind::rbrace);
            add_child(parent, node_kind::var_decl, "<error>", start);
            return;
        }
        std::string name;
        if (kind() == token_kind::identifier) {
            name = current().text;
            advance();
        } else {
            report("expected variable name");
        }
        const node_it declaration =
            add_child(parent, node_kind::var_decl, name, start, "", type);
        if (accept(token_kind::op_assign)) {
            parse_expression(declaration);
        }
        if (consume_semicolon) {
            expect(token_kind::semicolon, "';'");
        }
    }

    void parse_expression_statement(node_it parent, bool consume_semicolon = true) {
        const auto start = current().pos;
        const node_it statement = add_child(parent, node_kind::expr_stmt, "", start);
        parse_expression(statement);
        if (consume_semicolon) {
            expect(token_kind::semicolon, "';'");
        }
    }

    void parse_if(node_it parent, int loop_depth) {
        const auto start = current().pos;
        advance(); // if
        const node_it statement = add_child(parent, node_kind::if_stmt, "", start);
        expect(token_kind::lparen, "'('");
        if (kind() == token_kind::rparen) {
            report("empty condition in if");
            advance();
        } else {
            parse_expression(statement);
            expect(token_kind::rparen, "')'");
        }
        parse_block(statement, loop_depth);
        while (kind() == token_kind::kw_elif) {
            const auto elif_start = current().pos;
            advance();
            const node_it branch = add_child(statement, node_kind::elif_stmt, "", elif_start);
            expect(token_kind::lparen, "'('");
            if (kind() != token_kind::rparen) {
                parse_expression(branch);
            }
            expect(token_kind::rparen, "')'");
            parse_block(branch, loop_depth);
        }
        if (kind() == token_kind::kw_else) {
            const auto else_start = current().pos;
            advance();
            const node_it branch = add_child(statement, node_kind::else_stmt, "", else_start);
            parse_block(branch, loop_depth);
        }
    }

    void parse_while(node_it parent, int loop_depth) {
        const auto start = current().pos;
        advance(); // while
        const node_it statement = add_child(parent, node_kind::while_stmt, "", start);
        expect(token_kind::lparen, "'('");
        if (kind() != token_kind::rparen) {
            parse_expression(statement);
        }
        expect(token_kind::rparen, "')'");
        parse_block(statement, loop_depth + 1);
    }

    void parse_for(node_it parent, int loop_depth) {
        const auto start = current().pos;
        advance(); // for
        const node_it statement = add_child(parent, node_kind::for_stmt, "", start);
        expect(token_kind::lparen, "'('");

        if (kind() != token_kind::semicolon) {
            if (is_type_start()) {
                parse_declaration(statement, false);
            } else {
                parse_expression_statement(statement, false);
            }
        }
        bool header_ok = accept(token_kind::semicolon);
        if (!header_ok) {
            report("expected ';' in for header");
            skip_to_rparen();
            parse_block(statement, loop_depth + 1);
            return;
        }
        if (kind() != token_kind::semicolon) {
            parse_expression(statement);
        }
        header_ok = accept(token_kind::semicolon);
        if (!header_ok) {
            report("expected ';' in for header");
            skip_to_rparen();
            parse_block(statement, loop_depth + 1);
            return;
        }
        if (kind() != token_kind::rparen) {
            parse_expression(statement);
        }
        if (!accept(token_kind::rparen)) {
            report("expected ')' in for header");
            skip_to_rparen();
        }
        parse_block(statement, loop_depth + 1);
    }

    // --- Выражения ----------------------------------------------------------

    static bool is_assign_op(token_kind kind) {
        return contains(kind, {token_kind::op_assign, token_kind::op_plus_assign,
                               token_kind::op_minus_assign, token_kind::op_mul_assign,
                               token_kind::op_div_assign, token_kind::op_mod_assign,
                               token_kind::op_and_assign, token_kind::op_or_assign,
                               token_kind::op_xor_assign, token_kind::op_shl_assign,
                               token_kind::op_shr_assign});
    }

    static bool is_unary_op(token_kind kind) {
        return contains(kind, {token_kind::op_plus, token_kind::op_minus,
                               token_kind::op_not, token_kind::op_tilde,
                               token_kind::op_star, token_kind::op_amp});
    }

    template <class Next>
    node_it binary_level(node_it parent, Next next,
                         std::initializer_list<token_kind> operators) {
        node_it lhs = next(parent);
        while (contains(kind(), operators)) {
            const auto pos = current().pos;
            const std::string op = current().text;
            advance();
            const node_it binary =
                add_child(parent, node_kind::binary_expr, "", pos, op);
            attach(lhs, binary);
            next(binary);
            lhs = binary;
        }
        return lhs;
    }

    node_it parse_expression(node_it parent) { return parse_assignment(parent); }

    node_it parse_assignment(node_it parent) {
        node_it lhs = parse_binary(parent, 0);
        if (is_assign_op(kind())) {
            const auto pos = current().pos;
            const std::string op = current().text;
            advance();
            const node_it binary =
                add_child(parent, node_kind::binary_expr, "", pos, op);
            attach(lhs, binary);
            parse_assignment(binary);
            return binary;
        }
        return lhs;
    }

    node_it parse_binary(node_it parent, int level) {
        switch (level) {
        case 0: return binary_level(parent, [this](node_it p) { return parse_binary(p, 1); },
                                    {token_kind::op_or});
        case 1: return binary_level(parent, [this](node_it p) { return parse_binary(p, 2); },
                                    {token_kind::op_and});
        case 2: return binary_level(parent, [this](node_it p) { return parse_binary(p, 3); },
                                    {token_kind::op_pipe});
        case 3: return binary_level(parent, [this](node_it p) { return parse_binary(p, 4); },
                                    {token_kind::op_caret});
        case 4: return binary_level(parent, [this](node_it p) { return parse_binary(p, 5); },
                                    {token_kind::op_amp});
        case 5: return binary_level(parent, [this](node_it p) { return parse_binary(p, 6); },
                                    {token_kind::op_eq, token_kind::op_ne});
        case 6: return binary_level(parent, [this](node_it p) { return parse_binary(p, 7); },
                                    {token_kind::op_lt, token_kind::op_le,
                                     token_kind::op_gt, token_kind::op_ge});
        case 7: return binary_level(parent, [this](node_it p) { return parse_binary(p, 8); },
                                    {token_kind::op_shl, token_kind::op_shr});
        case 8: return binary_level(parent, [this](node_it p) { return parse_binary(p, 9); },
                                    {token_kind::op_plus, token_kind::op_minus});
        default: return binary_level(parent, [this](node_it p) { return parse_unary(p); },
                                     {token_kind::op_star, token_kind::op_slash,
                                      token_kind::op_percent});
        }
    }

    node_it parse_unary(node_it parent) {
        if (is_unary_op(kind())) {
            const auto pos = current().pos;
            const std::string op = current().text;
            advance();
            const node_it unary =
                add_child(parent, node_kind::unary_expr, "", pos, op);
            parse_unary(unary);
            return unary;
        }
        return parse_postfix(parent);
    }

    node_it parse_postfix(node_it parent) {
        node_it node = parse_primary(parent);
        while (true) {
            if (accept(token_kind::lparen)) {
                const auto pos = current().pos;
                const node_it call = add_child(parent, node_kind::call_expr, "", pos, "()");
                attach(node, call);
                if (kind() != token_kind::rparen) {
                    parse_expression(call);
                    while (accept(token_kind::comma)) {
                        parse_expression(call);
                    }
                }
                if (!accept(token_kind::rparen)) {
                    report("expected ')' after call arguments");
                    if (kind() != token_kind::semicolon && kind() != token_kind::rbrace &&
                        kind() != token_kind::end_of_file) {
                        skip_to_rparen();
                    }
                }
                node = call;
                continue;
            }
            if (accept(token_kind::lbracket)) {
                const auto pos = current().pos;
                const node_it index = add_child(parent, node_kind::index_expr, "", pos, "[]");
                attach(node, index);
                parse_expression(index);
                if (!accept(token_kind::rbracket)) {
                    report("expected ']' after index expression");
                    skip_to(token_kind::rbracket);
                }
                node = index;
                continue;
            }
            if (kind() == token_kind::op_dot || kind() == token_kind::op_arrow) {
                const auto pos = current().pos;
                const std::string op = current().text;
                advance();
                const node_it member =
                    add_child(parent, node_kind::member_expr, "", pos, op);
                attach(node, member);
                if (kind() == token_kind::identifier) {
                    member->data().text = current().text;
                    advance();
                } else {
                    report("expected field name after '" + op + "'");
                }
                node = member;
                continue;
            }
            break;
        }
        return node;
    }

    node_it parse_primary(node_it parent) {
        switch (kind()) {
        case token_kind::int_literal:
        case token_kind::char_literal:
        case token_kind::string_literal:
        case token_kind::kw_true:
        case token_kind::kw_false:
        case token_kind::kw_null: {
            const frontend::token_t token = current();
            advance();
            node_kind literal = node_kind::int_literal;
            if (token.kind == token_kind::char_literal) {
                literal = node_kind::char_literal;
            } else if (token.kind == token_kind::string_literal) {
                literal = node_kind::string_literal;
            } else if (token.kind == token_kind::kw_true ||
                       token.kind == token_kind::kw_false ||
                       token.kind == token_kind::kw_null) {
                literal = node_kind::bool_literal;
            }
            return add_child(parent, literal, token.text, token.pos);
        }
        case token_kind::identifier: {
            const frontend::token_t token = current();
            advance();
            return add_child(parent, node_kind::identifier, token.text, token.pos);
        }
        case token_kind::lparen: {
            advance();
            const node_it inner = parse_expression(parent);
            if (!accept(token_kind::rparen)) {
                report("expected ')' after expression");
                if (kind() != token_kind::semicolon && kind() != token_kind::rbrace &&
                    kind() != token_kind::end_of_file) {
                    skip_to_rparen();
                }
            }
            return inner;
        }
        default:
            report(std::string("expected expression, got ") + ilyxacc::token_name(kind()));
            if (is_assign_op(kind())) {
                advance();
                return parse_primary(parent);
            }
            if (!contains(kind(), {token_kind::semicolon, token_kind::rparen,
                                   token_kind::rbrace, token_kind::comma,
                                   token_kind::end_of_file})) {
                advance();
            }
            return add_child(parent, node_kind::unknown, "<error>", current().pos);
        }
    }

    const std::vector<frontend::token_t>& tokens_;
    frontend::ast_t& ast_;
    std::vector<ilyxacc::diagnostic_t>& errors_;
    std::size_t index_ = 0;
    node_it root_;
};

// --- Семантический анализ: области видимости и типы -------------------------

using frontend::fundamental_type;
using frontend::type_t;

type_t type_or_i32(const std::optional<type_t>& type) {
    type_t result;
    result.value = fundamental_type::i32;
    return type.value_or(result);
}

type_t make_pointer(type_t pointee) {
    type_t result;
    result.value = std::make_shared<frontend::pointer_type>(
        frontend::pointer_type{std::move(pointee)});
    return result;
}

type_t make_array(type_t element, std::size_t size) {
    type_t result;
    result.value = std::make_shared<frontend::array_type>(
        frontend::array_type{std::move(element), size});
    return result;
}

type_t make_named(std::string name) {
    type_t result;
    result.value = frontend::named_type{std::move(name)};
    return result;
}

type_t make_fundamental(fundamental_type kind) {
    type_t result;
    result.value = kind;
    return result;
}

std::string type_name(const type_t& type) {
    if (const auto* value = std::get_if<fundamental_type>(&type.value)) {
        switch (*value) {
        case fundamental_type::i32:  return "i32";
        case fundamental_type::bool_: return "bool";
        case fundamental_type::char_: return "char";
        case fundamental_type::void_: return "void";
        }
    }
    if (const auto* value =
            std::get_if<std::shared_ptr<frontend::pointer_type>>(&type.value)) {
        return "ptr$ " + type_name((*value)->pointee);
    }
    if (const auto* value =
            std::get_if<std::shared_ptr<frontend::array_type>>(&type.value)) {
        return "array$ " + type_name((*value)->element) + " [" +
               std::to_string((*value)->size) + "]";
    }
    if (const auto* value = std::get_if<frontend::named_type>(&type.value)) {
        return value->name;
    }
    return "<unknown>";
}

bool is_fundamental(const type_t& type, fundamental_type expected) {
    const auto* value = std::get_if<fundamental_type>(&type.value);
    return value != nullptr && *value == expected;
}

bool is_null(const type_t& type) {
    const auto* value = std::get_if<frontend::named_type>(&type.value);
    return value != nullptr && value->name == "$null";
}

bool is_numeric(const type_t& type) {
    return is_fundamental(type, fundamental_type::i32) ||
           is_fundamental(type, fundamental_type::char_);
}

bool is_bool(const type_t& type) {
    return is_fundamental(type, fundamental_type::bool_);
}

bool is_pointer(const type_t& type) {
    return std::holds_alternative<std::shared_ptr<frontend::pointer_type>>(type.value);
}

bool is_array(const type_t& type) {
    return std::holds_alternative<std::shared_ptr<frontend::array_type>>(type.value);
}

const type_t* inner_type(const type_t& type) {
    if (const auto* pointer =
            std::get_if<std::shared_ptr<frontend::pointer_type>>(&type.value)) {
        return &(*pointer)->pointee;
    }
    if (const auto* array =
            std::get_if<std::shared_ptr<frontend::array_type>>(&type.value)) {
        return &(*array)->element;
    }
    return nullptr;
}

bool types_equal(const type_t& lhs, const type_t& rhs) {
    if (lhs.value.index() != rhs.value.index()) {
        return false;
    }
    if (const auto* value = std::get_if<fundamental_type>(&lhs.value)) {
        return *value == *std::get_if<fundamental_type>(&rhs.value);
    }
    if (const auto* pointer =
            std::get_if<std::shared_ptr<frontend::pointer_type>>(&lhs.value)) {
        const auto* other =
            std::get_if<std::shared_ptr<frontend::pointer_type>>(&rhs.value);
        return types_equal((*pointer)->pointee, (*other)->pointee);
    }
    if (const auto* array =
            std::get_if<std::shared_ptr<frontend::array_type>>(&lhs.value)) {
        const auto* other =
            std::get_if<std::shared_ptr<frontend::array_type>>(&rhs.value);
        return (*array)->size == (*other)->size &&
               types_equal((*array)->element, (*other)->element);
    }
    if (const auto* value = std::get_if<frontend::named_type>(&lhs.value)) {
        return value->name == std::get_if<frontend::named_type>(&rhs.value)->name;
    }
    return false;
}

bool types_compatible(const type_t& lhs, const type_t& rhs) {
    if (is_null(lhs) && is_pointer(rhs)) {
        return true;
    }
    if (is_null(rhs) && is_pointer(lhs)) {
        return true;
    }
    if (is_numeric(lhs) && is_numeric(rhs)) {
        return true;
    }
    if (is_array(lhs) && is_pointer(rhs)) {
        return types_equal(*inner_type(lhs), *inner_type(rhs));
    }
    if (is_pointer(lhs) && is_array(rhs)) {
        return types_equal(*inner_type(lhs), *inner_type(rhs));
    }
    if (is_array(lhs) && is_array(rhs)) {
        return types_equal(*inner_type(lhs), *inner_type(rhs));
    }
    return types_equal(lhs, rhs);
}

bool is_comparison(const std::string& op) {
    return op == "==" || op == "!=" || op == "<" || op == "<=" ||
           op == ">" || op == ">=";
}

bool is_assignment(const std::string& op) {
    return op == "=" || op == "+=" || op == "-=" || op == "*=" ||
           op == "/=" || op == "%=" || op == "&=" || op == "|=" ||
           op == "^=" || op == "<<=" || op == ">>=";
}

struct symbol_t {
    type_t type;
    node_kind kind = node_kind::unknown;
};

struct scope_t {
    scope_t* parent = nullptr;
    std::unordered_map<std::string, symbol_t> symbols;

    const symbol_t* find(const std::string& name) const {
        const auto it = symbols.find(name);
        if (it != symbols.end()) {
            return &it->second;
        }
        return parent != nullptr ? parent->find(name) : nullptr;
    }
};

struct function_info_t {
    type_t result;
    std::vector<type_t> params;
};

struct struct_info_t {
    std::vector<std::pair<std::string, type_t>> fields;
};

class semantic_t {
public:
    semantic_t(frontend::ast_t& ast, std::vector<ilyxacc::diagnostic_t>& errors)
        : ast_(ast), errors_(errors), root_(ast.nodes().begin()) {}

    void run() {
        collect_declarations();
        register_builtins();

        scope_t global;
        for (auto child = root_->out_edges().begin();
             child != root_->out_edges().end(); ++child) {
            visit((*child)->succ(), global, nullptr);
        }
    }

private:
    void report(node_it node, const std::string& message) {
        errors_.push_back({node->data().pos, message});
    }

    void check_condition(node_it node, scope_t& scope) {
        auto type = infer(node, scope);
        if (type && !is_bool(*type) && !is_null(*type)) {
            report(node, "condition must be bool, got " + type_name(*type));
        }
    }

    std::vector<node_it> children(node_it node) const {
        std::vector<node_it> result;
        for (auto it = node->out_edges().begin(); it != node->out_edges().end(); ++it) {
            result.push_back((*it)->succ());
        }
        return result;
    }

    void collect_declarations() {
        for (auto it = root_->out_edges().begin(); it != root_->out_edges().end(); ++it) {
            const node_it node = (*it)->succ();
            if (node->data().kind == node_kind::struct_decl) {
                struct_info_t info;
                for (const node_it field : children(node)) {
                    if (field->data().kind == node_kind::field_decl) {
                        info.fields.emplace_back(field->data().text,
                                                 type_or_i32(field->data().type));
                    }
                }
                structs_[node->data().text] = std::move(info);
                continue;
            }
            if (node->data().kind == node_kind::function_decl) {
                function_info_t info;
                info.result = type_or_i32(node->data().type);
                for (const node_it parameter : children(node)) {
                    if (parameter->data().kind == node_kind::parameter_decl) {
                        info.params.push_back(type_or_i32(parameter->data().type));
                    }
                }
                functions_[node->data().text] = std::move(info);
            }
        }
    }

    void register_builtins() {
        type_t chars = make_array(make_fundamental(fundamental_type::char_), 0);
        functions_["prints"] = {make_fundamental(fundamental_type::void_), {chars}};
        functions_["printi"] = {make_fundamental(fundamental_type::void_),
                                {make_fundamental(fundamental_type::i32)}};
        functions_["printc"] = {make_fundamental(fundamental_type::void_),
                                {make_fundamental(fundamental_type::char_)}};
        functions_["printb"] = {make_fundamental(fundamental_type::void_),
                                {make_fundamental(fundamental_type::bool_)}};
    }

    void declare(node_it node, scope_t& scope, const type_t& type,
                 node_kind kind) {
        const std::string& name = node->data().text;
        if (scope.symbols.count(name) != 0) {
            report(node, "redeclaration of '" + name + "' in the same scope");
            return;
        }
        scope.symbols[name] = symbol_t{type, kind};
        node->data().type = type;
    }

    void visit(node_it node, scope_t& scope, const function_info_t* function) {
        switch (node->data().kind) {
        case node_kind::translation_unit:
        case node_kind::struct_decl:
        case node_kind::field_decl:
        case node_kind::parameter_decl:
            return;
        case node_kind::function_decl: {
            const std::string& name = node->data().text;
            const auto found = functions_.find(name);
            const function_info_t* info =
                found != functions_.end() ? &found->second : nullptr;
            scope_t function_scope;
            function_scope.parent = &scope;
            for (const node_it child : children(node)) {
                if (child->data().kind == node_kind::parameter_decl) {
                    const type_t type = type_or_i32(child->data().type);
                    declare(child, function_scope, type, node_kind::parameter_decl);
                }
            }
            for (const node_it child : children(node)) {
                if (child->data().kind == node_kind::block) {
                    visit(child, function_scope, info);
                }
            }
            return;
        }
        case node_kind::block: {
            scope_t block_scope;
            block_scope.parent = &scope;
            for (const node_it child : children(node)) {
                visit(child, block_scope, function);
            }
            return;
        }
        case node_kind::var_decl: {
            const type_t declared = type_or_i32(node->data().type);
            node->data().type = declared;
            const auto kids = children(node);
            if (!kids.empty()) {
                auto initializer = infer(kids.front(), scope);
                if (initializer && !types_compatible(declared, *initializer)) {
                    report(kids.front(), "cannot initialize '" + node->data().text +
                                             "' of type " + type_name(declared) +
                                             " with " + type_name(*initializer));
                }
            }
            declare(node, scope, declared, node_kind::var_decl);
            return;
        }
        case node_kind::if_stmt:
        case node_kind::elif_stmt:
        case node_kind::while_stmt: {
            for (const node_it child : children(node)) {
                if (child->data().kind == node_kind::block) {
                    visit(child, scope, function);
                } else {
                    check_condition(child, scope);
                }
            }
            return;
        }
        case node_kind::else_stmt:
            for (const node_it child : children(node)) {
                visit(child, scope, function);
            }
            return;
        case node_kind::for_stmt: {
            scope_t for_scope;
            for_scope.parent = &scope;
            const auto kids = children(node);
            bool condition_checked = false;
            for (const node_it child : kids) {
                if (child->data().kind == node_kind::block) {
                    visit(child, for_scope, function);
                } else if (child->data().kind == node_kind::var_decl) {
                    visit(child, for_scope, function);
                } else if (!condition_checked && child->data().kind ==
                                                     node_kind::binary_expr &&
                           is_comparison(child->data().op)) {
                    check_condition(child, for_scope);
                    condition_checked = true;
                } else {
                    visit(child, for_scope, function);
                }
            }
            return;
        }
        case node_kind::return_stmt: {
            const auto kids = children(node);
            if (kids.empty()) {
                return;
            }
            auto type = infer(kids.front(), scope);
            if (type && function && !types_compatible(function->result, *type)) {
                report(kids.front(), "return type mismatch: expected " +
                                         type_name(function->result) + ", got " +
                                         type_name(*type));
            }
            return;
        }
        case node_kind::expr_stmt:
            for (const node_it child : children(node)) {
                infer(child, scope);
            }
            return;
        case node_kind::break_stmt:
        case node_kind::continue_stmt:
            return;
        default:
            infer(node, scope);
            return;
        }
    }

    std::optional<type_t> infer(node_it node, scope_t& scope) {
        auto& data = node->data();
        switch (data.kind) {
        case node_kind::int_literal:
            data.type = make_fundamental(fundamental_type::i32);
            return data.type;
        case node_kind::bool_literal:
            data.type = data.text == "null"
                            ? make_named("$null")
                            : make_fundamental(fundamental_type::bool_);
            return data.type;
        case node_kind::char_literal:
            data.type = make_fundamental(fundamental_type::char_);
            return data.type;
        case node_kind::string_literal:
            data.type = make_array(make_fundamental(fundamental_type::char_),
                                   data.text.size() + 1);
            return data.type;
        case node_kind::identifier: {
            const symbol_t* symbol = scope.find(data.text);
            if (symbol == nullptr) {
                report(node, "undeclared identifier '" + data.text + "'");
                data.type.reset();
                return std::nullopt;
            }
            data.type = symbol->type;
            return data.type;
        }
        case node_kind::binary_expr:
            return infer_binary(node, scope);
        case node_kind::unary_expr:
            return infer_unary(node, scope);
        case node_kind::call_expr:
            return infer_call(node, scope);
        case node_kind::index_expr:
            return infer_index(node, scope);
        case node_kind::member_expr:
            return infer_member(node, scope);
        default:
            data.type.reset();
            return std::nullopt;
        }
    }

    std::optional<type_t> infer_binary(node_it node, scope_t& scope) {
        const auto kids = children(node);
        if (kids.size() < 2) {
            node->data().type.reset();
            return std::nullopt;
        }
        auto lhs = infer(kids[0], scope);
        auto rhs = infer(kids[1], scope);
        const std::string& op = node->data().op;

        if (is_assignment(op)) {
            if (!lhs || !rhs) {
                node->data().type.reset();
                return std::nullopt;
            }
            if (op == "=") {
                if (!types_compatible(*lhs, *rhs)) {
                    report(node, "assignment type mismatch: " + type_name(*lhs) +
                                     " = " + type_name(*rhs));
                }
            } else if (!is_numeric(*lhs) || !is_numeric(*rhs)) {
                report(node, "operator " + op + " requires numeric operands");
            }
            node->data().type = *lhs;
            return node->data().type;
        }

        if (is_comparison(op)) {
            if (lhs && rhs && !types_compatible(*lhs, *rhs)) {
                report(node, "incompatible types in comparison: " +
                                 type_name(*lhs) + " and " + type_name(*rhs));
            }
            node->data().type = make_fundamental(fundamental_type::bool_);
            return node->data().type;
        }

        if (op == "&&" || op == "||") {
            if (lhs && !is_bool(*lhs)) {
                report(node, "operator " + op + " requires bool operands");
            }
            if (rhs && !is_bool(*rhs)) {
                report(node, "operator " + op + " requires bool operands");
            }
        } else if (lhs && rhs && (!is_numeric(*lhs) || !is_numeric(*rhs))) {
            report(node, "operator " + op + " requires numeric operands");
        }

        node->data().type = make_fundamental(
            (op == "&&" || op == "||") ? fundamental_type::bool_
                                       : fundamental_type::i32);
        return node->data().type;
    }

    std::optional<type_t> infer_unary(node_it node, scope_t& scope) {
        const auto kids = children(node);
        if (kids.empty()) {
            node->data().type.reset();
            return std::nullopt;
        }
        auto operand = infer(kids.front(), scope);
        const std::string& op = node->data().op;
        if (op == "!") {
            if (operand && !is_bool(*operand)) {
                report(node, "operator ! requires bool operand");
            }
            node->data().type = make_fundamental(fundamental_type::bool_);
        } else if (op == "*") {
            const type_t* inner = operand ? inner_type(*operand) : nullptr;
            if (inner == nullptr) {
                if (operand) {
                    report(node, "cannot dereference " + type_name(*operand));
                }
                node->data().type.reset();
                return std::nullopt;
            }
            node->data().type = *inner;
        } else if (op == "&") {
            const node_kind child_kind = kids.front()->data().kind;
            if (child_kind != node_kind::identifier &&
                child_kind != node_kind::member_expr &&
                child_kind != node_kind::index_expr) {
                report(node, "operator & requires an lvalue");
            }
            if (!operand) {
                node->data().type.reset();
                return std::nullopt;
            }
            node->data().type = make_pointer(*operand);
        } else {
            if (operand && !is_numeric(*operand)) {
                report(node, "operator " + op + " requires numeric operand");
            }
            node->data().type = make_fundamental(fundamental_type::i32);
        }
        return node->data().type;
    }

    std::optional<type_t> infer_call(node_it node, scope_t& scope) {
        const auto kids = children(node);
        if (kids.empty() || kids.front()->data().kind != node_kind::identifier) {
            report(node, "call target is not a function name");
            node->data().type.reset();
            return std::nullopt;
        }
        const std::string& name = kids.front()->data().text;
        const auto found = functions_.find(name);
        if (found == functions_.end()) {
            report(node, "call of undeclared function '" + name + "'");
            node->data().type.reset();
            return std::nullopt;
        }

        std::vector<std::optional<type_t>> arguments;
        for (std::size_t i = 1; i < kids.size(); ++i) {
            arguments.push_back(infer(kids[i], scope));
        }
        const function_info_t& info = found->second;
        if (arguments.size() != info.params.size()) {
            report(node, "function '" + name + "' expects " +
                             std::to_string(info.params.size()) +
                             " arguments, got " + std::to_string(arguments.size()));
        }
        const std::size_t count = std::min(arguments.size(), info.params.size());
        for (std::size_t i = 0; i < count; ++i) {
            if (arguments[i] && !types_compatible(info.params[i], *arguments[i])) {
                report(kids[i + 1], "argument " + std::to_string(i + 1) +
                                        " of '" + name + "': expected " +
                                        type_name(info.params[i]) + ", got " +
                                        type_name(*arguments[i]));
            }
        }
        node->data().type = info.result;
        return node->data().type;
    }

    std::optional<type_t> infer_index(node_it node, scope_t& scope) {
        const auto kids = children(node);
        if (kids.size() < 2) {
            node->data().type.reset();
            return std::nullopt;
        }
        auto base = infer(kids[0], scope);
        auto index = infer(kids[1], scope);
        if (index && !is_numeric(*index)) {
            report(kids[1], "array index must be numeric");
        }
        const type_t* element = base ? inner_type(*base) : nullptr;
        if (element == nullptr) {
            if (base) {
                report(node, "cannot index value of type " + type_name(*base));
            }
            node->data().type.reset();
            return std::nullopt;
        }
        node->data().type = *element;
        return node->data().type;
    }

    std::optional<type_t> infer_member(node_it node, scope_t& scope) {
        const auto kids = children(node);
        if (kids.empty()) {
            node->data().type.reset();
            return std::nullopt;
        }
        auto base = infer(kids.front(), scope);
        const type_t* struct_type = base ? &*base : nullptr;
        if (node->data().op == "->") {
            struct_type = base ? inner_type(*base) : nullptr;
        }
        if (struct_type == nullptr) {
            if (base) {
                report(node, "member access requires a structure, got " +
                                 type_name(*base));
            }
            node->data().type.reset();
            return std::nullopt;
        }
        const auto* named = std::get_if<frontend::named_type>(&struct_type->value);
        if (named == nullptr) {
            report(node, "unknown structure type " + type_name(*struct_type));
            node->data().type.reset();
            return std::nullopt;
        }
        const auto found = structs_.find(named->name);
        if (found == structs_.end()) {
            report(node, "undeclared structure '" + named->name + "'");
            node->data().type.reset();
            return std::nullopt;
        }
        for (const auto& [field, type] : found->second.fields) {
            if (field == node->data().text) {
                node->data().type = type;
                return node->data().type;
            }
        }
        report(node, "structure '" + named->name + "' has no field '" +
                         node->data().text + "'");
        node->data().type.reset();
        return std::nullopt;
    }

    frontend::ast_t& ast_;
    std::vector<ilyxacc::diagnostic_t>& errors_;
    frontend::ast_t::node_iterator root_;
    std::unordered_map<std::string, function_info_t> functions_;
    std::unordered_map<std::string, struct_info_t> structs_;
};

} // namespace

int main(int argc, char** argv) {
    bool lex_only = false;
    bool show_ast = false;
    bool optimize = false;
    bool show_cfg = false;
    std::string emit_path;
    std::string path;
    const char* usage =
        "usage: frontend <file.ilyxa> [--lex] [-fshow-ast] [-femit-c=<file>] "
        "[-O0|-O1] [-fshow-cfg]\n";
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--lex") {
            lex_only = true;
        } else if (arg == "-fshow-ast") {
            show_ast = true;
        } else if (arg == "-O1") {
            optimize = true;
        } else if (arg == "-O0") {
            optimize = false;
        } else if (arg == "-fshow-cfg") {
            show_cfg = true;
        } else if (arg.rfind("-femit-c=", 0) == 0) {
            emit_path = arg.substr(std::string("-femit-c=").size());
        } else if (path.empty()) {
            path = arg;
        } else {
            std::cerr << usage;
            return 2;
        }
    }
    if (path.empty()) {
        std::cerr << usage;
        return 2;
    }

    std::ifstream input(path);
    if (!input) {
        std::cerr << "cannot open " << path << "\n";
        return 2;
    }
    const std::string source{std::istreambuf_iterator<char>(input),
                             std::istreambuf_iterator<char>()};

    ilyxacc::lexer_t lexer(source, path);
    const auto tokens = lexer.tokenize();

    if (lex_only) {
        std::cout << "=== Tokens (" << tokens.size() << ") ===\n";
        for (const auto& token : tokens) {
            std::cout << token.pos.line << ":" << token.pos.column << "  "
                      << ilyxacc::token_name(token.kind);
            if (!token.text.empty()) {
                std::cout << "  \"" << token.text << "\"";
            }
            std::cout << "\n";
        }
    }

    std::cout << "=== Lexical errors (" << lexer.errors().size() << ") ===\n";
    for (const auto& error : lexer.errors()) {
        std::cout << ilyxacc::format_diagnostic(path, error) << "\n";
    }

    if (lex_only) {
        return lexer.errors().empty() ? 0 : 1;
    }

    frontend::ast_t ast;
    std::vector<ilyxacc::diagnostic_t> errors;
    parser_t parser(tokens, ast, errors);
    parser.parse_unit();

    std::vector<ilyxacc::diagnostic_t> semantic_errors;
    semantic_t semantic(ast, semantic_errors);
    semantic.run();

    (void)parser.root();
    std::cout << "=== Syntax errors (" << errors.size() << ") ===\n";
    for (const auto& error : errors) {
        std::cout << ilyxacc::format_diagnostic(path, error) << "\n";
    }
    std::cout << "=== Semantic errors (" << semantic_errors.size() << ") ===\n";
    for (const auto& error : semantic_errors) {
        std::cout << ilyxacc::format_diagnostic(path, error) << "\n";
    }

    bool ir_ok = true;
    if (!emit_path.empty() || show_cfg) {
        hir::module_t module;
        if (!backend::translate_ast_to_hir(ast, module)) {
            std::cerr << "AST to HIR translation failed\n";
            return 2;
        }
        if (optimize) {
            const auto stats = backend::optimize_hir(module);
            std::cout << "Optimization: folded " << stats.constant_folded
                      << ", simplified " << stats.algebra_simplified
                      << ", removed " << stats.dead_removed
                      << ", strength " << stats.strength_reduced
                      << ", unreachable " << stats.unreachable_removed << "\n";
        }

        const auto ir_errors = backend::verify_hir(module);
        ir_ok = ir_errors.empty();
        if (!ir_errors.empty()) {
            std::cout << "=== IR errors (" << ir_errors.size() << ") ===\n";
            for (const auto& error : ir_errors) {
                std::cout << error.function << ":" << error.operation << ": error: "
                          << error.message << "\n";
            }
        }

        if (!emit_path.empty()) {
            const auto lowering = backend::lower_to_lir(module);
            std::cout << "Lowering: registers " << lowering.registers_allocated
                      << ", stack slots " << lowering.stack_slots_created << "\n";
            std::ofstream output(emit_path);
            if (!output) {
                std::cerr << "cannot open " << emit_path << "\n";
                return 2;
            }
            backend::emit_c(module, output);
            std::cout << "C code written to " << emit_path << "\n";
        }

        if (show_cfg) {
            std::filesystem::create_directories("graphdots");
            const std::string stem = std::filesystem::path(path).stem().string();
            for (const auto& function : module.functions) {
                hir::function_t copy = function;
                const auto cfg = backend::build_cfg(copy);
                const std::string cfg_path =
                    "graphdots/" + stem + "_cfg_" + function.name + ".dot";
                std::ofstream cfg_out(cfg_path);
                if (cfg_out) {
                    cfg_out << backend::cfg_to_dot(copy, cfg);
                    std::cout << "CFG written to " << cfg_path << "\n";
                }
            }
        }
    }

    const bool valid = ast.check();

    if (show_ast) {
        std::cout << "AST nodes: " << ast.nodes().size()
                  << ", valid: " << (valid ? "YES" : "NO") << "\n";

        std::filesystem::create_directories("graphdots");
        const std::string stem = std::filesystem::path(path).stem().string();
        const std::string dot_path = "graphdots/" + stem + ".dot";
        ast.write_dot(dot_path,
                      [](const frontend::ast_node_t& node) {
                          std::string label = node_name(node.kind);
                          if (!node.text.empty()) {
                              label += ": " + node.text;
                          }
                          if (!node.op.empty()) {
                              label += " [" + node.op + "]";
                          }
                          return label;
                      },
                      []() { return std::string(); });
        std::cout << "DOT written to " << dot_path << "\n";
    }

    return (errors.empty() && lexer.errors().empty() &&
            semantic_errors.empty() && ir_ok && valid)
               ? 0
               : 1;
}
