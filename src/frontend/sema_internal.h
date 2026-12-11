/* Shared by the parts of semantic analysis:
 *
 *   sema.c       order of the passes, name lookup, type names, conversions
 *   sema_decl.c  first pass: functions, classes, methods and fields
 *   sema_expr.c  types of expressions
 *   sema_stmt.c  statements and control flow
 */
#ifndef KRAIT_SEMA_INTERNAL_H
#define KRAIT_SEMA_INTERNAL_H

#include "diag.h"
#include "sema.h"
#include "symtab.h"

typedef struct Sema {
    Program *program;
    Scope *globals;
    Scope *scope;           /* where names are looked up and defined now */
    FuncDef *func;          /* the function being checked, or NULL at module level */
    int order;              /* module level: position of the current statement */
    int loop_depth;
    List *global_names;     /* const char, named by "global" in this function */
    List *used_names;       /* const char, used so far in this function */
} Sema;

bool names_contain(const List *names, const char *name);

/* sema.c */
Type *resolve_type(Sema *s, const TypeName *name);      /* reports unknown types */
Symbol *lookup(Sema *s, const char *name, Loc loc);     /* reports and returns NULL */

/* Convert e to the type if Python would allow it without losing anything:
 * bool -> int -> float, and None -> object. Returns NULL if not allowed. */
Expr *convert(Expr *e, Type *to);
Expr *cast_to(Expr *e, Type *to);                       /* always wraps e */

/* sema_decl.c */
void declare_program(Sema *s);

#endif
