#include "ast.hpp"
#include "token.hpp"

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

} // namespace

int main(int argc, char** argv) {
    bool lex_only = false;
    bool show_ast = false;
    std::string path;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--lex") {
            lex_only = true;
        } else if (arg == "-fshow-ast") {
            show_ast = true;
        } else if (path.empty()) {
            path = arg;
        } else {
            std::cerr << "usage: frontend <file.ilyxa> [--lex] [-fshow-ast]\n";
            return 2;
        }
    }
    if (path.empty()) {
        std::cerr << "usage: frontend <file.ilyxa> [--lex] [-fshow-ast]\n";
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

    (void)parser.root();
    std::cout << "=== Syntax errors (" << errors.size() << ") ===\n";
    for (const auto& error : errors) {
        std::cout << ilyxacc::format_diagnostic(path, error) << "\n";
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

    return (errors.empty() && lexer.errors().empty() && valid) ? 0 : 1;
}
