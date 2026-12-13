#pragma once

// Псевдоассемблер Ilyxa поверх C
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

extern uint64_t r[16];

// Память кадра стека. r[15] = sp (вершина), r[14] = bp (начало кадра).
extern uint8_t ilyxa_stack[1 << 20];

// --- Движение значений и арифметика ----------------------------------------
#define MOV(dst, src)       ((dst) = (uint64_t)(src))
#define ADD(dst, a, b)      ((dst) = (uint64_t)((a) + (b)))
#define SUB(dst, a, b)      ((dst) = (uint64_t)((a) - (b)))
#define MUL(dst, a, b)      ((dst) = (uint64_t)((a) * (b)))
#define DIV(dst, a, b)      ((dst) = (uint64_t)((a) / (b)))
#define MOD(dst, a, b)      ((dst) = (uint64_t)((a) % (b)))
#define AND(dst, a, b)      ((dst) = (uint64_t)((a) & (b)))
#define OR(dst, a, b)       ((dst) = (uint64_t)((a) | (b)))
#define XOR(dst, a, b)      ((dst) = (uint64_t)((a) ^ (b)))
#define SHL(dst, a, b)      ((dst) = (uint64_t)((a) << (b)))
#define SHR(dst, a, b)      ((dst) = (uint64_t)((a) >> (b)))
#define NOT(dst, a)         ((dst) = (uint64_t)(~(a)))
#define NEG(dst, a)         ((dst) = (uint64_t)(-(a)))

// --- Сравнения: результат 0/1 ----------------------------------------------
#define CMP_EQ(dst, a, b)   ((dst) = (uint64_t)((a) == (b)))
#define CMP_NE(dst, a, b)   ((dst) = (uint64_t)((a) != (b)))
#define CMP_LT(dst, a, b)   ((dst) = (uint64_t)((a) < (b)))
#define CMP_LE(dst, a, b)   ((dst) = (uint64_t)((a) <= (b)))
#define CMP_GT(dst, a, b)   ((dst) = (uint64_t)((a) > (b)))
#define CMP_GE(dst, a, b)   ((dst) = (uint64_t)((a) >= (b)))

// --- Переходы ---------------------------------------------------------------
#define JMP(label)          goto label
#define BR(flag, yes, no)   do { if ((flag)) goto yes; else goto no; } while (0)
#define LABEL(name)         name:
#define RET()               return

// --- Память ----------------------------------------------------------------
#define LOAD8(dst, base, off)  ((dst) = (uint64_t)*((uint8_t*)(base) + (off)))
#define LOAD32(dst, base, off) ((dst) = (uint64_t)*((int32_t*)(base) + (off)))
#define LOAD64(dst, base, off) ((dst) = (uint64_t)*((uint64_t*)(base) + (off)))
#define STORE8(src, base, off) (*((uint8_t*)(base) + (off)) = (uint8_t)(src))
#define STORE32(src, base, off) (*((int32_t*)(base) + (off)) = (int32_t)(src))
#define STORE64(src, base, off) (*((uint64_t*)(base) + (off)) = (uint64_t)(src))

// --- Адреса ----------------------------------------------------------------
#define LEA(dst, object)    ((dst) = (uint64_t)(uintptr_t) & (object))
#define LEA_FN(dst, fn)     ((dst) = (uint64_t)(uintptr_t)(void (*)(void)) & (fn))
#define ELEM_PTR(dst, base, index, stride) \
    ((dst) = (uint64_t)((uint8_t*)(base) + (uint64_t)(index) * (uint64_t)(stride)))
#define FIELD_PTR(dst, base, offset) \
    ((dst) = (uint64_t)((uint8_t*)(base) + (uint64_t)(offset)))

// --- Вызовы ----------------------------------------------------------------
#define CALL_NAME(name)     ((name)())
#define CALL_PTR(reg)       (((void (*)(void))(uintptr_t)(reg))())

// --- Преобразования типов ---------------------------------------------------
#define CAST_I32(dst, src)  ((dst) = (uint64_t)(int64_t)(int32_t)(src))
#define CAST_CHAR(dst, src) ((dst) = (uint64_t)(int64_t)(int8_t)(src))
#define CAST_BOOL(dst, src) ((dst) = (uint64_t)((src) != 0))

// --- Системные вызовы и heap -----------------------------------------------
uint64_t ilyxa_open(uint64_t path, uint64_t flags, uint64_t mode);
uint64_t ilyxa_read(uint64_t fd, uint64_t buffer, uint64_t count);
uint64_t ilyxa_write(uint64_t fd, uint64_t buffer, uint64_t count);
uint64_t ilyxa_close(uint64_t fd);
uint64_t ilyxa_malloc(uint64_t size);
uint64_t ilyxa_free(uint64_t pointer);

// Встроенные функции печати.
void ilyxa_prints(void);
void ilyxa_printi(void);
void ilyxa_printc(void);
void ilyxa_printb(void);

#define SYS_OPEN(path, flags, mode)   ilyxa_open((path), (flags), (mode))
#define SYS_READ(fd, buf, count)      ilyxa_read((fd), (buf), (count))
#define SYS_WRITE(fd, buf, count)     ilyxa_write((fd), (buf), (count))
#define SYS_CLOSE(fd)                 ilyxa_close((fd))
#define HEAP_ALLOC(size)              ilyxa_malloc((size))
#define HEAP_FREE(ptr)                ilyxa_free((ptr))

// --- Точка входа ------------------------------------------------------------
#define ILYXA_ENTRY(generated_main)                       \
    int main(int argc, char** argv) {                     \
        r[15] = (uint64_t)(uintptr_t)ilyxa_stack;         \
        r[14] = r[15];                                    \
        r[0] = (uint64_t)argc;                            \
        r[1] = (uint64_t)(uintptr_t)argv;                 \
        (generated_main)();                               \
        return (int)r[0];                                 \
    }

#ifdef __cplusplus
}
#endif
