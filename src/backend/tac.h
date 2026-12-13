/* Three-address code: the format shared by the code generator and optimizer
 * (Muaz) and the x86 code generator (Bilal).
 *
 * Each instruction is a quadruple: an operation, up to two arguments and a
 * result. The tree has already been type checked, so every operand knows its
 * class (int, float or reference) and no instruction ever mixes classes.
 *
 * ---- Operands --------------------------------------------------------------
 *
 *   t1, t2 ...     temporaries, numbered from 1 in each function
 *   x              a variable: a Symbol with kind SYM_GLOBAL, SYM_LOCAL or
 *                  SYM_PARAM, and the size and offset from the symbol table
 *   42  2.5        int and float constants
 *   "text"         a str constant: a reference to a string with this text
 *   None           the null reference
 *
 * Classes, and the bytes a value takes on 32-bit x86:
 *
 *   TC_INT    4    int and bool. A bool is 0 or 1
 *   TC_FLOAT  8    float, as a double
 *   TC_REF    4    str, list or object, as a pointer. None is 0
 *
 * ---- Instructions ----------------------------------------------------------
 *
 *   L1:                    TAC_LABEL       label
 *   goto L1                TAC_GOTO        label
 *   if a goto L1           TAC_IF          a, label        jump when a is not 0
 *   ifFalse a goto L1      TAC_IF_FALSE    a, label        jump when a is 0
 *
 *   r = a                  TAC_COPY        r, a
 *   r = a + b              TAC_ADD         r, a, b         also - * / // % **
 *   r = -a                 TAC_NEG         r, a
 *   r = not a              TAC_NOT         r, a            a is 0 or 1
 *   r = a < b              TAC_LT          r, a, b         also == != <= > >=;
 *                                                          r is an int, 0 or 1
 *   r = (float) a          TAC_I2F         r, a            int to float
 *   r = (int) a            TAC_F2I         r, a            float to int, toward zero
 *
 *   r = *(a + 8)           TAC_LOAD        r, a, offset    read memory at a + offset
 *   *(a + 8) = b           TAC_STORE       a, b, offset    write b at a + offset
 *   check a                TAC_CHECK       a               runtime error if a is None
 *
 *   param a                TAC_PARAM       a               one argument
 *   r = call f, 2          TAC_CALL        r, func, nargs  r is OPD_NONE when unused
 *   return a               TAC_RETURN      a               a is OPD_NONE for no value
 *
 * Arithmetic follows Python, not C:
 *
 *   - Both arguments and the result have the same class, except that the
 *     result of a comparison is always an int.
 *   - / only appears on floats. // and % round toward negative infinity, for
 *     int and for float: -7 // 2 is -4 and -7 % 3 is 2.
 *   - /, // and % stop the program with "division by zero" when b is 0.
 *   - int ** int is an int. float ** float is a float.
 *   - == and != also compare two references (for "is" and "is not").
 *     <, <=, > and >= only appear on int and float.
 *
 * LOAD and STORE move as many bytes as the class of the value: 8 for a float,
 * 4 otherwise. The offset is a constant number of bytes. Fields of an object
 * are at their symbol's offset. A list element is at offset 0 of the address
 * that krait_list_at, krait_list_push or krait_list_pop returns.
 *
 * ---- Calls -----------------------------------------------------------------
 *
 * A call is preceded by one PARAM for each argument, first argument first,
 * with no other instruction in between. nargs says how many there are. With
 * cdecl the x86 code pushes them in the opposite order.
 *
 * TAC_CALL calls either a function of the program (func is set) or a
 * function of the runtime library (runtime is set). A method call passes the
 * object as its first argument. Each TacFunc ends with a RETURN. Returning
 * from <main> ends the program with exit code 0.
 *
 * ---- Runtime library -------------------------------------------------------
 *
 * Classes of arguments and results: I int, F float, R reference.
 *
 *   krait_print_int(I)  krait_print_bool(I)  krait_print_float(F)  krait_print_str(R)
 *                              print one value, as Python would, with no newline
 *   krait_input() R            read one line, without the newline
 *
 *   krait_str_concat(R, R) R   a new string, a + b
 *   krait_str_compare(R, R) I  below 0, 0 or above 0, like strcmp
 *   krait_str_len(R) I
 *   krait_str_index(R, I) R    a string of length 1; a negative index counts
 *                              from the end; outside the string is an error
 *   krait_str_from_int(I) R  krait_str_from_bool(I) R  krait_str_from_float(F) R
 *                              the text print would show
 *   krait_int_from_str(R) I  krait_float_from_str(R) F
 *                              parse the text; bad text is a runtime error
 *
 *   krait_list_new(I) R        an empty list whose elements take I bytes (4 or 8)
 *   krait_list_len(R) I
 *   krait_list_at(R, I) R      address of an element; negative counts from the
 *                              end; outside the list is an error
 *   krait_list_push(R) R       add an element at the end, return its address
 *   krait_list_pop(R) R        remove the last element, return its address. It
 *                              stays valid until the next push on that list.
 *                              Popping an empty list is an error
 *   krait_list_repeat(R, I) R  a new list with the elements repeated I times
 *
 *   krait_new(I) R             an object of I bytes, all zero
 *
 * An address from krait_list_at or krait_list_push is only used right away,
 * before anything else can change the list.
 */
#ifndef KRAIT_TAC_H
#define KRAIT_TAC_H

#include <stdbool.h>
#include "ast.h"
#include "symtab.h"

typedef enum TacClass {
    TC_INT,         /* int and bool, 4 bytes */
    TC_FLOAT,       /* float, 8 bytes */
    TC_REF          /* str, list or object, 4 bytes */
} TacClass;

typedef enum OperandKind {
    OPD_NONE,       /* no operand */
    OPD_TEMP,       /* temp */
    OPD_VAR,        /* var */
    OPD_INT,        /* int_val */
    OPD_FLOAT,      /* float_val */
    OPD_STR,        /* str_val */
    OPD_NULL        /* None */
} OperandKind;

typedef struct Operand {
    OperandKind kind;
    TacClass cls;
    union {
        int temp;               /* 1, 2, ... */
        Symbol *var;
        long long int_val;
        double float_val;
        const char *str_val;
    };
} Operand;

typedef enum TacOp {
    TAC_LABEL, TAC_GOTO, TAC_IF, TAC_IF_FALSE,
    TAC_COPY,
    TAC_ADD, TAC_SUB, TAC_MUL, TAC_DIV, TAC_FLOORDIV, TAC_MOD, TAC_POW,
    TAC_NEG, TAC_NOT,
    TAC_EQ, TAC_NE, TAC_LT, TAC_LE, TAC_GT, TAC_GE,
    TAC_I2F, TAC_F2I,
    TAC_LOAD, TAC_STORE, TAC_CHECK,
    TAC_PARAM, TAC_CALL, TAC_RETURN
} TacOp;

typedef struct TacInstr {
    TacOp op;
    Operand r;                  /* result */
    Operand a, b;               /* arguments */
    int label;                  /* LABEL, GOTO, IF, IF_FALSE: L1 is 1 */
    int offset;                 /* LOAD, STORE */
    int nargs;                  /* CALL */
    FuncDef *func;              /* CALL of a function of the program */
    const char *runtime;        /* CALL of the runtime library, e.g. "krait_print_int" */
    const char *note;           /* text printed after the instruction, or NULL */
} TacInstr;

typedef struct TacFunc {
    const char *name;           /* "factorial", "Account.deposit" or "<main>" */
    FuncDef *def;               /* NULL for <main>, the top-level code */
    List *code;                 /* TacInstr */
    int temp_count;             /* temps are t1 .. t<temp_count> */
    TacClass *temp_class;       /* temp_class[n] is the class of tn */
    int temp_cap;
} TacFunc;

typedef struct TacProgram {
    const Program *program;
    List *funcs;                /* TacFunc: functions and methods in source order, <main> last */
    TacFunc *main;
    int label_count;            /* labels are L1 .. L<label_count>, unique in the program */
} TacProgram;

/* ---- tac_gen.c ----------------------------------------------------------- */

TacProgram *tac_generate(const Program *program);

/* ---- tac.c --------------------------------------------------------------- */

TacClass tac_class(const Type *type);
int tac_class_size(TacClass cls);

Operand opd_temp(TacFunc *f, TacClass cls);         /* a new temp */
Operand opd_var(Symbol *sym);
Operand opd_int(long long value);
Operand opd_float(double value);
Operand opd_str(const char *text);
Operand opd_null(void);
bool opd_equal(Operand a, Operand b);
bool opd_is_const(Operand a);

TacInstr *tac_instr(TacOp op);
const char *tac_op_text(TacOp op);                  /* "+", "<", ... */
bool tac_is_binary(TacOp op);                       /* ADD .. POW and EQ .. GE */
bool tac_is_compare(TacOp op);                      /* EQ .. GE */

/* The operand an instruction writes, or NULL. A STORE writes memory, not an operand. */
Operand *tac_def(TacInstr *in);
/* The operands it reads: fills uses[0..1], returns how many. */
int tac_uses(TacInstr *in, Operand **uses);
/* Instructions that do more than set their result. */
bool tac_has_effect(const TacInstr *in);

void tac_print(const TacProgram *tac);
int tac_count(const TacProgram *tac);               /* instructions, without labels */

/* ---- optimize.c ---------------------------------------------------------- */

/* Improve the code in place, in the same format. The program prints the same
 * with or without it. Off with --no-opt. */
void tac_optimize(TacProgram *tac);

#endif
