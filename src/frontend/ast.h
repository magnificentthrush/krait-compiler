/* Syntax tree.
 *
 * The parser builds the tree. Semantic analysis then fills in the fields
 * marked "sema" and may replace an expression with a converted one. The back
 * end reads the finished tree; docs/AST.md lists what it can rely on.
 */
#ifndef KRAIT_AST_H
#define KRAIT_AST_H

#include <stdbool.h>
#include "util.h"

typedef struct Type Type;
typedef struct Symbol Symbol;
typedef struct Scope Scope;
typedef struct Expr Expr;
typedef struct Stmt Stmt;
typedef struct FuncDef FuncDef;
typedef struct ClassDef ClassDef;

typedef enum Op {
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_FLOORDIV, OP_MOD, OP_POW,    /* binary */
    OP_NEG, OP_POS, OP_NOT,                                         /* unary */
    OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE, OP_IS, OP_IS_NOT,     /* compare */
    OP_AND, OP_OR                                                   /* logical */
} Op;

/* A type as written in the source: int, list[int], Point, "Point", None. */
typedef struct TypeName {
    const char *name;
    struct TypeName *elem;      /* the T in list[T], or NULL */
    Loc loc;
} TypeName;

/* ---- expressions --------------------------------------------------------- */

typedef enum ExprKind {
    EX_INT, EX_FLOAT, EX_BOOL, EX_STR, EX_NONE,
    EX_NAME, EX_LIST,
    EX_UNARY,       /* unary:  OP_NEG OP_POS OP_NOT */
    EX_BINARY,      /* binary: OP_ADD .. OP_POW */
    EX_COMPARE,     /* binary: OP_EQ .. OP_IS_NOT */
    EX_LOGICAL,     /* binary: OP_AND OP_OR */
    EX_CALL, EX_ATTR, EX_INDEX,
    EX_CAST         /* only created by sema: convert operand to this node's type */
} ExprKind;

typedef enum CallKind {
    CALL_UNRESOLVED,
    CALL_FUNCTION,      /* func(args) */
    CALL_METHOD,        /* self.func(args) */
    CALL_CONSTRUCTOR,   /* cls(args) */
    CALL_BUILTIN        /* builtin(args), or self.builtin(args) for list methods */
} CallKind;

typedef enum Builtin {
    BI_PRINT, BI_INPUT, BI_LEN, BI_ABS, BI_MIN, BI_MAX,
    BI_APPEND, BI_POP,
    /* These never reach the back end: sema turns them into casts and loops. */
    BI_INT, BI_FLOAT, BI_STR, BI_BOOL, BI_RANGE
} Builtin;

/* A keyword argument. Only print(sep=, end=) uses them. */
typedef struct Keyword {
    const char *name;
    Expr *value;
    Loc loc;
} Keyword;

struct Expr {
    ExprKind kind;
    Loc loc;
    Type *type;                                                     /* sema */
    union {
        long long int_val;
        double float_val;
        bool bool_val;
        const char *str_val;
        struct { const char *name; Symbol *sym; /* sema */ } name;
        struct { List *elems; /* Expr */ } list;
        struct { Op op; Expr *operand; } unary;
        struct { Op op; Expr *left, *right; } binary;
        struct {
            Expr *callee;           /* as written; use the resolved fields below */
            List *args;             /* Expr */
            List *keywords;         /* Keyword */
            CallKind kind;                                          /* sema */
            FuncDef *func;          /* FUNCTION and METHOD             sema */
            ClassDef *cls;          /* CONSTRUCTOR                     sema */
            Builtin builtin;        /* BUILTIN                         sema */
            Expr *self;             /* object of a method call         sema */
            Expr *sep, *end;        /* print only                      sema */
        } call;
        struct { Expr *object; const char *name; Symbol *field; /* sema */ } attr;
        struct { Expr *object, *index; } index;
        struct { Expr *operand; } cast;
    };
};

/* ---- statements ---------------------------------------------------------- */

typedef enum StmtKind {
    ST_EXPR, ST_ASSIGN, ST_UPDATE, ST_IF, ST_WHILE, ST_FOR,
    ST_BREAK, ST_CONTINUE, ST_PASS, ST_RETURN, ST_GLOBAL,
    ST_IMPORT, ST_FUNC, ST_CLASS
} StmtKind;

struct Stmt {
    StmtKind kind;
    Loc loc;
    union {
        Expr *expr;                                 /* EXPR, and RETURN (may be NULL) */
        struct {
            Expr *target;                           /* NAME, ATTR or INDEX */
            TypeName *annotation;                   /* or NULL */
            Expr *value;                            /* NULL in "x: int" */
        } assign;
        struct { Expr *target; Op op; Expr *value; } update;        /* x += 1 */
        struct { Expr *cond; List *then, *otherwise; } if_;         /* otherwise may be NULL */
        struct { Expr *cond; List *body; } while_;
        struct {
            Expr *target;                           /* always a NAME */
            Expr *iterable;                         /* the list, or range(...) as written */
            List *body;
            bool is_range;                                          /* sema */
            Expr *start, *stop, *step;              /* range only      sema */
        } for_;
        struct { List *names; /* const char */ } global;
        struct { const char *module, *name; } import;   /* name is NULL in "import x" */
        FuncDef *func;
        ClassDef *cls;
    };
};

typedef struct Param {
    const char *name;
    TypeName *annotation;       /* NULL only for self */
    Loc loc;
    Symbol *sym;                                                    /* sema */
} Param;

struct FuncDef {
    const char *name;
    List *params;               /* Param; a method's first one is self */
    TypeName *returns;          /* NULL when there is no "->" */
    List *body;                 /* Stmt */
    Loc loc;
    ClassDef *owner;            /* the class of a method, else NULL    sema */
    Type *type;                 /* return type                         sema */
    Scope *scope;               /* parameters and locals               sema */
};

struct ClassDef {
    const char *name;
    bool is_struct;             /* marked @dataclass */
    List *body;                 /* Stmt, as written */
    Loc loc;
    List *fields;               /* Symbol, in memory order             sema */
    List *methods;              /* FuncDef                             sema */
    FuncDef *init;              /* __init__, or NULL                   sema */
    Scope *scope;               /* fields and methods                  sema */
};

typedef struct Program {
    List *body;                 /* Stmt, the whole file in order */
    List *funcs;                /* FuncDef, without methods            sema */
    List *classes;              /* ClassDef                            sema */
    Scope *globals;             /* global variables, functions, classes  sema */
} Program;

/* ---- construction and printing ------------------------------------------- */

Expr *expr_new(ExprKind kind, Loc loc);
Expr *expr_binary(ExprKind kind, Op op, Loc loc, Expr *left, Expr *right);
Expr *expr_unary(Op op, Loc loc, Expr *operand);
Stmt *stmt_new(StmtKind kind, Loc loc);
TypeName *type_name_new(const char *name, TypeName *elem, Loc loc);

const char *op_text(Op op);

/* Print the tree. Types are shown once semantic analysis has set them. */
void ast_print(const Program *program);

/* Implemented by the Bison parser. Never returns NULL; check
 * diag_error_count() for syntax errors. */
Program *parse(const char *source);

#endif
