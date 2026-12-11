/* Syntax tree. Only the operators are needed until the parser is written. */
#ifndef KRAIT_AST_H
#define KRAIT_AST_H

#include "util.h"

typedef enum Op {
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_FLOORDIV, OP_MOD, OP_POW
} Op;

#endif
