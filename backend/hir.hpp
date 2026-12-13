#pragma once

#include "ast.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace hir {

enum class op_kind : unsigned char {
    mov,
    constant,
    add, sub, mul, div_, mod,
    and_, or_, xor_, shl, shr, not_, neg,
    cmp_eq, cmp_ne, cmp_lt, cmp_le, cmp_gt, cmp_ge,
    lea, lea_fn,
    load8, load32, load64,
    store8, store32, store64,
    elem_ptr, field_ptr,
    cast_i32, cast_char, cast_bool,
    label, jmp, br,
    call, call_ptr,
    ret
};

struct object_t {
    enum class storage : unsigned char {
        physical,
        local,
        global,
        constant,
        string,
        function,
        stack_slot
    };

    storage kind = storage::local;
    std::string name;                  // имя C-идентификатора
    frontend::type_t type;
    bool typed = false;                // тип явно известен (не значение по умолчанию)
    uint64_t value = 0;                // для константы
    std::vector<unsigned char> bytes;  // для строки
    std::size_t storage_size = 0;      // >0 для агрегатов (массив/структура)
    std::size_t stride = 8;            // для массива
};

struct operation_t {
    op_kind kind = op_kind::mov;
    int dst = -1;
    int first = -1;
    int second = -1;
    std::vector<int> args;             // аргументы вызова
    std::string text;                  // имя метки/функции
    std::string text2;                 // вторая метка для br
    uint64_t immediate = 0;            // смещение поля / шаг элемента
};

struct function_t {
    std::string name;                  // имя сгенерированной C-функции
    std::vector<int> parameters;       // объекты, инициализируемые из r[0..]
    std::vector<operation_t> operations;
    std::vector<int> locals;           // локальные объекты функции

    // Результат lower_to_lir: выделенные регистры и кадр стека.
    int frame_size_object = -1;        // константа размера кадра
    std::vector<int> allocated_registers;                 // физические r[N]
    std::vector<std::pair<int, int>> register_spills;     // r[N] -> stack slot id
};

struct module_t {
    std::vector<object_t> objects;
    std::vector<function_t> functions;

    int add_object(object_t object) {
        const int id = static_cast<int>(objects.size());
        objects.push_back(std::move(object));
        return id;
    }
};

} // namespace hir
