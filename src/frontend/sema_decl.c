/* First pass: collect every function, class, method and field before any body
 * is checked, so that functions can call each other in any order. */
#include "sema_internal.h"

#include <string.h>

/* ---- which names does a block assign? ------------------------------------ */

/* Walk a block (and nested blocks) and list every name it assigns, plus the
 * names it declares 'global'. */
static void collect_names(const List *stmts, List *assigned, List *globals)
{
    for (int i = 0; stmts && i < stmts->count; i++) {
        const Stmt *st = stmts->items[i];
        const Expr *target = NULL;

        switch (st->kind) {
        case ST_ASSIGN: target = st->assign.target; break;
        case ST_UPDATE: target = st->update.target; break;
        case ST_FOR:
            target = st->for_.target;
            collect_names(st->for_.body, assigned, globals);
            break;
        case ST_WHILE:
            collect_names(st->while_.body, assigned, globals);
            break;
        case ST_IF:
            collect_names(st->if_.then, assigned, globals);
            collect_names(st->if_.otherwise, assigned, globals);
            break;
        case ST_GLOBAL:
            for (int j = 0; j < st->global.names->count; j++)
                list_add(globals, st->global.names->items[j]);
            break;
        default: break;
        }
        if (target && target->kind == EX_NAME)
            list_add(assigned, (void *)target->name.name);
    }
}

/* Python rule: a name assigned anywhere in a function is local to it, unless
 * declared global. Remember those names in scope->will_assign. */
static void find_assigned_names(Scope *scope, const List *body)
{
    List *assigned = list_new(), *globals = list_new();

    collect_names(body, assigned, globals);
    for (int i = 0; i < assigned->count; i++)
        if (!names_contain(globals, assigned->items[i]))
            list_add(scope->will_assign, assigned->items[i]);
}

/* ---- functions ----------------------------------------------------------- */

/* Type of one parameter. Every parameter needs a written type, except self
 * in a method, which is the class itself. */
static Type *param_type(Sema *s, const FuncDef *f, const Param *p, int index)
{
    if (f->owner && index == 0) {
        if (strcmp(p->name, "self") != 0 || p->annotation)
            diag_error(p->loc, "the first parameter of a method must be 'self' without a type");
        return type_class(f->owner);
    }
    if (!p->annotation) {
        diag_error(p->loc, "parameter '%s' needs a type, for example '%s: int'", p->name, p->name);
        return &type_error;
    }
    return resolve_type(s, p->annotation);
}

/* Make the function's scope, put its parameters in it, and read its return
 * type. Its body is checked later, in check_functions(). */
static void declare_signature(Sema *s, FuncDef *f)
{
    f->scope = scope_new(f->name, s->globals);

    if (f->owner && f->params->count == 0)
        diag_error(f->loc, "method '%s' needs 'self' as its first parameter", f->name);
    for (int i = 0; i < f->params->count; i++) {
        Param *p = f->params->items[i];
        Type *type = param_type(s, f, p, i);

        if (scope_find(f->scope, p->name))
            diag_error(p->loc, "parameter '%s' is repeated", p->name);
        p->sym = scope_define(f->scope, p->name, SYM_PARAM, type, p->loc);
        p->sym->assigned = true;
    }

    if (!f->returns || strcmp(f->returns->name, "None") == 0)
        f->type = &type_none;
    else
        f->type = resolve_type(s, f->returns);
    find_assigned_names(f->scope, f->body);
}

/* ---- classes ------------------------------------------------------------- */

/* Field defaults must be constants: a literal or a negative number. */
static bool is_constant(const Expr *e)
{
    if (e->kind == EX_UNARY && e->unary.op == OP_NEG)
        return e->unary.operand->kind == EX_INT || e->unary.operand->kind == EX_FLOAT;
    return e->kind <= EX_NONE;
}

static Type *constant_type(const Expr *e)
{
    switch (e->kind) {
    case EX_INT:   return &type_int;
    case EX_FLOAT: return &type_float;
    case EX_BOOL:  return &type_bool;
    case EX_STR:   return &type_str;
    case EX_UNARY: return constant_type(e->unary.operand);
    default:       return &type_none;
    }
}

/* Check the default value of a field written in the class body (y: float = 0.0). */
static Expr *field_default(Expr *value, const char *name, Type *type)
{
    Expr *converted;

    if (!is_constant(value)) {
        diag_error(value->loc, "the default of field '%s' must be a constant", name);
        return NULL;
    }
    value->type = constant_type(value);
    if (value->kind == EX_UNARY)
        value->unary.operand->type = value->type;
    converted = convert(value, type);
    if (!converted)
        diag_error(value->loc, "field '%s' is %s, but its default is %s", name,
                   type_text(type), type_text(value->type));
    return converted;
}

/* Report a second definition of a class member. */
static bool is_new_member(const ClassDef *cls, const char *name, Loc loc)
{
    const Symbol *old = scope_find(cls->scope, name);
    if (old)
        diag_error(loc, "'%s' is already defined in class '%s' on line %d", name, cls->name,
                   old->loc.line);
    return !old;
}

/* A field written in the class body: name: type = default. It gets a size
 * and an offset inside the object from scope_define(). */
static void declare_field(Sema *s, ClassDef *cls, Stmt *st)
{
    Expr *target = st->assign.target;
    const char *name = target->name.name;
    Loc loc = target->loc;
    Type *type;
    Symbol *field;

    if (!st->assign.annotation) {
        diag_error(loc, "field '%s' needs a type, for example '%s: int = 0'", name, name);
        return;
    }
    type = resolve_type(s, st->assign.annotation);
    if (!is_new_member(cls, name, loc))
        return;
    if (cls->is_struct && !st->assign.value && cls->fields->count > 0 &&
        ((Symbol *)cls->fields->items[cls->fields->count - 1])->init)
        diag_error(loc, "field '%s' needs a default, because the field before it has one", name);

    field = scope_define(cls->scope, name, SYM_FIELD, type, loc);
    field->assigned = true;
    target->name.sym = field;
    target->type = type;
    if (st->assign.value) {
        field->init = field_default(st->assign.value, name, type);
        if (field->init)
            st->assign.value = field->init;
    }
    list_add(cls->fields, field);
}

/* A def inside a class. __init__ becomes the constructor; other special
 * methods (__add__ ...) are not supported. */
static void declare_method(Sema *s, ClassDef *cls, FuncDef *f)
{
    size_t len = strlen(f->name);
    Symbol *sym;

    f->owner = cls;
    declare_signature(s, f);
    if (strcmp(f->name, "__init__") == 0) {
        if (cls->is_struct)
            diag_error(f->loc, "a @dataclass already has an __init__");
        if (f->type->kind != TY_NONE)
            diag_error(f->returns->loc, "__init__ cannot return a value");
        cls->init = f;
    } else if (len > 4 && strncmp(f->name, "__", 2) == 0 && strcmp(f->name + len - 2, "__") == 0) {
        diag_error(f->loc, "special method '%s' is not supported", f->name);
    }
    list_add(cls->methods, f);
    if (is_new_member(cls, f->name, f->loc)) {
        sym = scope_define(cls->scope, f->name, SYM_METHOD, f->type, f->loc);
        sym->func = f;
    }
}

/* Go through a class body: fields and methods are allowed, nothing else. */
static void declare_members(Sema *s, ClassDef *cls)
{
    for (int i = 0; i < cls->body->count; i++) {
        Stmt *st = cls->body->items[i];

        if (st->kind == ST_ASSIGN && st->assign.target->kind == EX_NAME)
            declare_field(s, cls, st);
        else if (st->kind == ST_FUNC)
            declare_method(s, cls, st->func);
        else if (st->kind != ST_PASS && !(st->kind == ST_EXPR && st->expr->kind == EX_STR))
            diag_error(st->loc, "a class body can only contain fields and methods");
    }
}

/* ---- top level ----------------------------------------------------------- */

static bool is_type_name(const char *name)
{
    static const char *const names[] = {"int", "float", "bool", "str", "list", "None"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (strcmp(name, names[i]) == 0)
            return true;
    return false;
}

/* Add a function or class to the global scope, reporting a second definition. */
static Symbol *declare_global(Sema *s, const char *name, SymbolKind kind, Type *type, Loc loc,
                              int order)
{
    const Symbol *old = scope_find(s->globals, name);
    Symbol *sym;

    if (old) {
        diag_error(loc, "'%s' is already defined on line %d", name, old->loc.line);
        return NULL;
    }
    sym = scope_define(s->globals, name, kind, type, loc);
    sym->order = order;
    return sym;
}

/* PASS 1. Declare every class and function first, then their members and
 * signatures. Because of this, code can call a function defined further down. */
void declare_program(Sema *s)
{
    const List *body = s->program->body;
    bool has_dataclass = false;

    /* Names first, so that types can refer to classes defined further down. */
    for (int i = 0; i < body->count; i++) {
        Stmt *st = body->items[i];
        Symbol *sym;

        if (st->kind == ST_IMPORT) {
            if (strcmp(st->import.module, "dataclasses") == 0 && st->import.name &&
                strcmp(st->import.name, "dataclass") == 0)
                has_dataclass = true;
            else
                diag_error(st->loc, "only 'from dataclasses import dataclass' can be imported");
        } else if (st->kind == ST_CLASS) {
            ClassDef *cls = st->cls;
            cls->scope = scope_new(cls->name, NULL);
            cls->fields = list_new();
            cls->methods = list_new();
            list_add(s->program->classes, cls);
            if (is_type_name(cls->name))
                diag_error(cls->loc, "'%s' is a built-in type", cls->name);
            if (cls->is_struct && !has_dataclass)
                diag_error(cls->loc, "add 'from dataclasses import dataclass' before this class");
            sym = declare_global(s, cls->name, SYM_CLASS, &type_none, cls->loc, i);
            if (sym) sym->cls = cls;
        } else if (st->kind == ST_FUNC) {
            list_add(s->program->funcs, st->func);
            sym = declare_global(s, st->func->name, SYM_FUNC, &type_none, st->func->loc, i);
            if (sym) sym->func = st->func;
        }
    }
    /* Then the members of each class and the signature of each function. */
    find_assigned_names(s->globals, body);

    for (int i = 0; i < s->program->classes->count; i++)
        declare_members(s, s->program->classes->items[i]);
    for (int i = 0; i < s->program->funcs->count; i++)
        declare_signature(s, s->program->funcs->items[i]);
}
