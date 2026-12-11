/* Symbol tables.
 *
 * Scopes are nested: built-in, then global, then one per function. A class has
 * its own scope, reached through an object rather than by name lookup.
 */
#ifndef KRAIT_SYMTAB_H
#define KRAIT_SYMTAB_H

#include "types.h"

#define SCOPE_BUCKETS 31

typedef enum SymbolKind {
    SYM_GLOBAL, SYM_LOCAL, SYM_PARAM, SYM_FIELD,    /* have storage */
    SYM_FUNC, SYM_METHOD, SYM_CLASS, SYM_BUILTIN
} SymbolKind;

struct Symbol {
    const char *name;
    SymbolKind kind;
    Type *type;             /* variable type, or a function's return type */
    Loc loc;                /* where it was first defined */

    /* Storage. offset counts from the start of the symbol's own area: all
     * globals, a function's locals, a function's parameters, or an object. */
    int size;
    int offset;

    Expr *init;             /* SYM_FIELD: default value, or NULL */
    FuncDef *func;          /* SYM_FUNC, SYM_METHOD */
    ClassDef *cls;          /* SYM_CLASS */
    Builtin builtin;        /* SYM_BUILTIN */

    bool assigned;          /* has a value by this point in the source */
    int order;              /* functions and classes: position in the file */
    Symbol *next;           /* same hash bucket */
};

struct Scope {
    const char *name;
    Scope *parent;
    Symbol *buckets[SCOPE_BUCKETS];
    List *symbols;          /* Symbol, in definition order */
    List *will_assign;      /* const char, names assigned anywhere in this scope */
    int var_bytes;          /* size of all globals, locals or fields */
    int param_bytes;        /* size of all parameters */
};

Scope *scope_new(const char *name, Scope *parent);
Symbol *scope_find(const Scope *scope, const char *name);       /* this scope only */

/* Add a name that is not in the scope yet, and give it storage if it needs any. */
Symbol *scope_define(Scope *scope, const char *name, SymbolKind kind, Type *type, Loc loc);

const char *signature_text(const FuncDef *func);                /* "(int, str) -> bool" */

/* Print every scope (--symbols). */
void symbols_print(const Program *program);

#endif
