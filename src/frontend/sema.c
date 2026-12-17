/* Semantic analysis, shared part: types, conversions, name lookup and the
 * driver analyze() that runs the four passes. */
#include "sema_internal.h"

#include <string.h>

/* True if the list of names contains this name. */
bool names_contain(const List *names, const char *name)
{
    for (int i = 0; i < names->count; i++)
        if (strcmp(names->items[i], name) == 0)
            return true;
    return false;
}

/* ---- types --------------------------------------------------------------- */

/* Turn a written type (int, list[int], Point) into a Type. A class name is
 * looked up in the global scope. */
Type *resolve_type(Sema *s, const TypeName *name)
{
    static const struct { const char *text; Type *type; } simple[] = {
        {"int", &type_int}, {"float", &type_float}, {"bool", &type_bool}, {"str", &type_str},
    };
    Symbol *sym;

    if (strcmp(name->name, "list") == 0) {
        Type *elem;
        if (!name->elem) {
            diag_error(name->loc, "a list needs an element type, for example list[int]");
            return &type_error;
        }
        elem = resolve_type(s, name->elem);
        return elem->kind == TY_ERROR ? elem : type_list(elem);
    }
    if (name->elem) {
        diag_error(name->loc, "'%s' does not take an element type", name->name);
        return &type_error;
    }
    if (strcmp(name->name, "None") == 0) {
        diag_error(name->loc, "None can only be used as a return type");
        return &type_error;
    }
    for (size_t i = 0; i < sizeof simple / sizeof simple[0]; i++)
        if (strcmp(name->name, simple[i].text) == 0)
            return simple[i].type;

    sym = scope_find(s->globals, name->name);
    if (sym && sym->kind == SYM_CLASS)
        return type_class(sym->cls);
    diag_error(name->loc, "unknown type '%s'", name->name);
    return &type_error;
}

/* ---- conversions --------------------------------------------------------- */

/* Wrap an expression in a Cast node. This is how the front end makes every
 * conversion explicit for the back end. */
Expr *cast_to(Expr *e, Type *to)
{
    Expr *cast = expr_new(EX_CAST, e->loc);
    cast->type = to;
    cast->cast.operand = e;
    return cast;
}

/* Implicit conversion of e to the type 'to', or NULL if Krait does not allow it.
 * Allowed: bool -> int, int/bool -> float (an int literal becomes a float
 * literal at once), and None -> any class. */
Expr *convert(Expr *e, Type *to)
{
    TypeKind from = e->type->kind;

    if (from == TY_ERROR || to->kind == TY_ERROR || type_equal(e->type, to))
        return e;
    if (e->kind == EX_INT && to->kind == TY_FLOAT) {
        Expr *literal = expr_new(EX_FLOAT, e->loc);
        literal->type = to;
        literal->float_val = (double)e->int_val;
        return literal;
    }
    if ((to->kind == TY_FLOAT && (from == TY_INT || from == TY_BOOL)) ||
        (to->kind == TY_INT && from == TY_BOOL))
        return cast_to(e, to);
    if (to->kind == TY_CLASS && e->kind == EX_NONE) {
        e->type = to;
        return e;
    }
    return NULL;
}

/* ---- names --------------------------------------------------------------- */

/* Find the symbol a name refers to, searching from the innermost scope out
 * to the global and built-in scopes, and report the Python errors: not
 * defined, used before assignment, or used before its definition. */
Symbol *lookup(Sema *s, const char *name, Loc loc)
{
    if (s->func)
        list_add(s->used_names, (void *)name);

    for (Scope *scope = s->scope; scope; scope = scope->parent) {
        Symbol *sym = scope_find(scope, name);

        if (sym && (sym->kind == SYM_FUNC || sym->kind == SYM_CLASS)) {
            if (!s->func && sym->order > s->order) {
                diag_error(loc, "'%s' is used before its definition on line %d",
                           name, sym->loc.line);
                return NULL;
            }
            return sym;
        }
        /* A global read inside a function may be assigned later in the file,
         * because the function runs when it is called. */
        if (sym && (sym->assigned || sym->kind == SYM_BUILTIN || scope != s->scope))
            return sym;
        /* Python makes a name local to a function if the function assigns it
         * anywhere, even when a global with the same name exists. */
        if (sym || (scope == s->scope && names_contain(scope->will_assign, name))) {
            const Symbol *global = s->func ? scope_find(s->globals, name) : NULL;
            if (global && global->kind == SYM_GLOBAL)
                diag_error(loc, "'%s' is local to this function and has no value yet "
                           "(add 'global %s' to change the global variable)", name, name);
            else
                diag_error(loc, "'%s' is used before it is assigned", name);
            return NULL;
        }
    }
    diag_error(loc, "'%s' is not defined", name);
    return NULL;
}

/* ---- passes -------------------------------------------------------------- */

/* The outermost scope: print, input, len, range, int, float, str, bool,
 * abs, min and max. */
static Scope *builtin_scope(void)
{
    static const struct { const char *name; Builtin id; Type *type; } table[] = {
        {"print", BI_PRINT, &type_none}, {"input", BI_INPUT, &type_str},
        {"len", BI_LEN, &type_int},      {"range", BI_RANGE, &type_none},
        {"int", BI_INT, &type_int},      {"float", BI_FLOAT, &type_float},
        {"str", BI_STR, &type_str},      {"bool", BI_BOOL, &type_bool},
        {"abs", BI_ABS, &type_int},      {"min", BI_MIN, &type_int},
        {"max", BI_MAX, &type_int},
    };
    Scope *scope = scope_new("built-in", NULL);

    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        Symbol *sym = scope_define(scope, table[i].name, SYM_BUILTIN, table[i].type, (Loc){0, 0});
        sym->builtin = table[i].id;
    }
    return scope;
}

/* Entry point of semantic analysis. Runs four passes over the tree:
 * 1. declare_program  collect functions, classes, fields and methods
 * 2. infer_fields     work out the types of self.x fields set in __init__
 * 3. check_module     check the top-level code, which types the globals
 * 4. check_functions  check every function and method body */
void analyze(Program *program)
{
    Sema s = {0};

    s.program = program;
    s.globals = s.scope = scope_new("global", builtin_scope());
    s.global_names = list_new();
    s.used_names = list_new();
    program->globals = s.globals;
    program->funcs = list_new();
    program->classes = list_new();

    /* Functions are checked last because they can read every global variable. */
    declare_program(&s);
    infer_fields(&s);
    check_module(&s);
    check_functions(&s);
}
