/* Statements and control flow. */
#include "sema_internal.h"

#include <string.h>

/* Both return true if the program can continue after the statement. That is
 * how missing returns and unreachable code are found. */
static bool check_stmt(Sema *s, Stmt *st);
static bool check_block(Sema *s, List *stmts);

/* ---- variables ----------------------------------------------------------- */

/* The scope an assigned name lives in: the global scope if the function
 * declared it 'global', otherwise the current scope. */
static Scope *home_scope(const Sema *s, const char *name)
{
    return s->func && names_contain(s->global_names, name) ? s->globals : s->scope;
}

/* The variable a name refers to when it is assigned, or NULL if it is new.
 * *ok is false if the name already belongs to a function or class. */
static Symbol *find_variable(const Sema *s, const Expr *target, bool *ok)
{
    Symbol *sym = scope_find(home_scope(s, target->name.name), target->name.name);

    *ok = !sym || (sym->kind != SYM_FUNC && sym->kind != SYM_CLASS);
    if (!*ok)
        diag_error(target->loc, "'%s' is already a %s, defined on line %d", sym->name,
                   sym->kind == SYM_FUNC ? "function" : "class", sym->loc.line);
    return sym;
}

/* Record the assignment, creating the variable the first time. */
static void bind_variable(Sema *s, Expr *target, Symbol *sym, Type *type, bool has_value)
{
    const char *name = target->name.name;

    if (!sym) {
        Scope *home = home_scope(s, name);
        sym = scope_define(home, name, home == s->globals ? SYM_GLOBAL : SYM_LOCAL, type,
                           target->loc);
    }
    if (has_value)
        sym->assigned = true;
    if (s->func)
        list_add(s->used_names, (void *)name);
    target->name.sym = sym;
    target->type = sym->type;
}

/* x = value or x: T = value. TYPE INFERENCE: the first assignment gives x its
 * type; every later assignment must have the same type. */
static void assign_name(Sema *s, Stmt *st)
{
    Expr *target = st->assign.target;
    const char *name = target->name.name;
    bool ok;
    Symbol *sym = find_variable(s, target, &ok);
    Type *type = sym ? sym->type : NULL;

    if (!ok) {
        target->type = &type_error;
        if (st->assign.value)
            check_expr(s, st->assign.value, NULL);
        return;
    }
    if (st->assign.annotation) {
        Type *written = resolve_type(s, st->assign.annotation);
        if (home_scope(s, name) != s->scope)
            diag_error(target->loc, "write the type of global '%s' where it is first assigned", name);
        else if (type && type->kind != TY_ERROR && !type_equal(type, written))
            diag_error(target->loc, "'%s' is already %s", name, type_text(type));
        type = written;
    }
    if (st->assign.value && type) {
        st->assign.value = check_as(s, st->assign.value, type, format("'%s'", name));
    } else if (st->assign.value) {
        st->assign.value = check_value(s, st->assign.value, NULL);
        type = st->assign.value->type;
        if (type->kind == TY_NONE) {
            diag_error(target->loc, "'%s' needs a type, for example '%s: SomeClass = None'",
                       name, name);
            type = &type_error;
        }
    }
    bind_variable(s, target, sym, type, st->assign.value != NULL);
}

/* True for self.x. */
static bool is_self_field(const Expr *e)
{
    return e->kind == EX_ATTR && e->attr.object->kind == EX_NAME &&
           strcmp(e->attr.object->name.name, "self") == 0;
}

/* True while checking the __init__ of a class. */
static bool in_init(const Sema *s)
{
    return s->func && s->func->owner && s->func->owner->init == s->func;
}

/* The characters of a string can be read but not replaced. */
static bool is_writable(Expr *target)
{
    if (target->kind != EX_INDEX || target->index.object->type->kind != TY_STR)
        return true;
    diag_error(target->loc, "the characters of a str cannot be changed");
    target->type = &type_error;
    return false;
}

/* Any assignment: to a name, a field p.x or a list element a[i]. */
static void check_assign(Sema *s, Stmt *st)
{
    Expr *target = st->assign.target;
    const char *what = "this element";

    if (target->kind == EX_NAME) {
        assign_name(s, st);
        return;
    }
    if (target->kind == EX_ATTR) {
        what = format("field '%s'", target->attr.name);
        /* infer_fields() has already read the type of self.x: T in __init__. */
        if (st->assign.annotation && !(is_self_field(target) && in_init(s)))
            diag_error(target->loc, "the type of a field can only be written in __init__ or "
                       "in the class body");
    }
    target = st->assign.target = check_expr(s, target, NULL);
    is_writable(target);
    if (st->assign.value)
        st->assign.value = check_as(s, st->assign.value, target->type, what);
}

/* x += value and the other update operators: the result must keep x's type. */
static void check_update(Sema *s, Stmt *st)
{
    Expr *target = st->update.target = check_expr(s, st->update.target, NULL);
    Expr *value = st->update.value = check_value(s, st->update.value, NULL);
    const char *op = op_text(st->update.op);
    Type *operand, *result;

    if (target->type->kind == TY_ERROR || value->type->kind == TY_ERROR || !is_writable(target))
        return;
    result = arithmetic_type(st->update.op, target->type, value, &operand);
    if (!result)
        diag_error(st->loc, "cannot use '%s=' with %s and %s", op, type_text(target->type),
                   type_text(value->type));
    else if (!type_equal(result, target->type))
        diag_error(st->loc, "'%s=' gives %s here, but the variable is %s", op, type_text(result),
                   type_text(target->type));
    else
        st->update.value = convert(value, operand);
}

/* ---- loops --------------------------------------------------------------- */

/* True if the loop is over range(...). */
static bool is_range(Sema *s, const Expr *e)
{
    const Symbol *sym;

    if (e->kind != EX_CALL || e->call.callee->kind != EX_NAME ||
        strcmp(e->call.callee->name.name, "range") != 0)
        return false;
    sym = lookup(s, "range", e->loc);
    return sym && sym->kind == SYM_BUILTIN;
}

/* A new int literal node, for the default start and step of range. */
static Expr *int_literal(int value, Loc loc)
{
    Expr *e = expr_new(EX_INT, loc);
    e->int_val = value;
    e->type = &type_int;
    return e;
}

/* Turn range(stop), range(start, stop) or range(start, stop, step) into all
 * three values. */
static void check_range(Sema *s, Stmt *st)
{
    Expr *call = st->for_.iterable;
    List *args = call->call.args;
    int n = args->count;

    st->for_.is_range = true;
    call->type = &type_none;
    if (call->call.keywords->count > 0)
        diag_error(call->loc, "keyword arguments only work with print");
    if (n < 1 || n > 3)
        diag_error(call->loc, "'range' takes 1 to 3 arguments, but %d given", n);
    for (int i = 0; i < n; i++)
        args->items[i] = check_as(s, args->items[i], &type_int, "a range value");

    st->for_.start = n >= 2 ? args->items[0] : int_literal(0, call->loc);
    st->for_.stop = n >= 2 ? args->items[1] : n == 1 ? args->items[0] : int_literal(0, call->loc);
    st->for_.step = n >= 3 ? args->items[2] : int_literal(1, call->loc);
    if (st->for_.step->kind == EX_INT && st->for_.step->int_val == 0)
        diag_error(st->for_.step->loc, "the step of a range cannot be zero");
}

/* Returns true if the body contains a break for this loop. */
static bool check_loop_body(Sema *s, List *body)
{
    bool outer = s->has_break, found;

    s->has_break = false;
    s->loop_depth++;
    check_block(s, body);
    s->loop_depth--;
    found = s->has_break;
    s->has_break = outer;
    return found;
}

/* for x in range(...) gives x the type int; for x in items gives x the
 * element type of the list. */
static void check_for(Sema *s, Stmt *st)
{
    Expr *target = st->for_.target;
    Type *type = &type_error;
    Symbol *sym;
    bool ok;

    if (is_range(s, st->for_.iterable)) {
        check_range(s, st);
        type = &type_int;
    } else {
        Expr *list = st->for_.iterable = check_value(s, st->for_.iterable, NULL);
        if (list->type->kind == TY_LIST)
            type = list->type->elem;
        else if (list->type->kind != TY_ERROR)
            diag_error(list->loc, "cannot loop over %s, only over a list or range(...)",
                       type_text(list->type));
    }

    sym = find_variable(s, target, &ok);
    if (ok) {
        if (sym && sym->type->kind != TY_ERROR && type->kind != TY_ERROR &&
            !type_equal(sym->type, type))
            diag_error(target->loc, "'%s' is %s, but this loop gives it %s", sym->name,
                       type_text(sym->type), type_text(type));
        bind_variable(s, target, sym, type, true);
    }
    check_loop_body(s, st->for_.body);
}

/* while cond: body. 'while True' without a break never ends, so the code
 * after it cannot be reached. */
static bool check_while(Sema *s, Stmt *st)
{
    Expr *cond = st->while_.cond = check_condition(s, st->while_.cond);
    bool has_break = check_loop_body(s, st->while_.body);
    bool forever = cond->kind == EX_BOOL && cond->bool_val;

    return !forever || has_break;
}

/* ---- other statements ---------------------------------------------------- */

/* return: only in a function, and the value must match the '-> type'. */
static void check_return(Sema *s, Stmt *st)
{
    if (!s->func) {
        diag_error(st->loc, "'return' is only allowed in a function");
    } else if (s->func->type->kind == TY_NONE) {
        if (st->expr && st->expr->kind != EX_NONE)
            diag_error(st->expr->loc, "'%s' has no '-> type', so it cannot return a value",
                       s->func->name);
        st->expr = NULL;
    } else if (!st->expr) {
        diag_error(st->loc, "'%s' must return %s", s->func->name, type_text(s->func->type));
    } else {
        st->expr = check_as(s, st->expr, s->func->type,
                            format("the return value of '%s'", s->func->name));
    }
}

/* global x: x must be an existing global, not used earlier in the function. */
static void check_global(Sema *s, const Stmt *st)
{
    if (!s->func) {
        diag_error(st->loc, "'global' is only allowed in a function");
        return;
    }
    for (int i = 0; i < st->global.names->count; i++) {
        const char *name = st->global.names->items[i];
        const Symbol *global = scope_find(s->globals, name);

        if (scope_find(s->scope, name))
            diag_error(st->loc, "'%s' is already a local name", name);
        else if (names_contain(s->used_names, name))
            diag_error(st->loc, "'%s' is used before this 'global'", name);
        else if (!global || global->kind != SYM_GLOBAL)
            diag_error(st->loc, "there is no global variable '%s'", name);
        else
            list_add(s->global_names, (void *)name);
    }
}

/* Check one statement. Returns false if the statement never lets the program
 * continue (return, break, continue, endless loop). This control-flow
 * information finds missing returns and unreachable code. */
static bool check_stmt(Sema *s, Stmt *st)
{
    switch (st->kind) {
    case ST_EXPR: {
        ExprKind written = st->expr->kind;
        st->expr = check_expr(s, st->expr, NULL);
        /* A string on its own is a docstring. */
        if (written != EX_CALL && written != EX_STR && st->expr->type->kind != TY_ERROR)
            diag_warn(st->loc, "this expression has no effect");
        return true;
    }
    case ST_ASSIGN: check_assign(s, st); return true;
    case ST_UPDATE: check_update(s, st); return true;
    /* An if can continue if either branch can continue. */
    case ST_IF: {
        bool then, otherwise;
        st->if_.cond = check_condition(s, st->if_.cond);
        then = check_block(s, st->if_.then);
        otherwise = st->if_.otherwise ? check_block(s, st->if_.otherwise) : true;
        return then || otherwise;
    }
    case ST_WHILE: return check_while(s, st);
    case ST_FOR:   check_for(s, st); return true;
    /* break and continue are only allowed in a loop (loop_depth > 0). */
    case ST_BREAK:
    case ST_CONTINUE:
        if (s->loop_depth == 0)
            diag_error(st->loc, "'%s' is only allowed in a loop",
                       st->kind == ST_BREAK ? "break" : "continue");
        if (st->kind == ST_BREAK)
            s->has_break = true;
        return false;
    case ST_PASS:   return true;
    case ST_RETURN: check_return(s, st); return false;
    case ST_GLOBAL: check_global(s, st); return true;
    case ST_IMPORT:
    case ST_FUNC:
    case ST_CLASS:
        diag_error(st->loc, "%s must be at the top level of the file",
                   st->kind == ST_IMPORT ? "an import"
                   : st->kind == ST_FUNC ? "a function" : "a class");
        return true;
    }
    return true;
}

/* Check a list of statements and warn about code after a return or break. */
static bool check_block(Sema *s, List *stmts)
{
    bool reachable = true, warned = false;

    for (int i = 0; i < stmts->count; i++) {
        Stmt *st = stmts->items[i];
        if (!reachable && !warned) {
            diag_warn(st->loc, "this code can never run");
            warned = true;
        }
        if (!check_stmt(s, st))
            reachable = false;
    }
    return reachable;
}

/* ---- functions, fields and the module ------------------------------------ */

/* Switch to a function's scope before checking its body, and back after. */
static void enter_function(Sema *s, FuncDef *f)
{
    s->func = f;
    s->scope = f->scope;
    s->loop_depth = 0;
    s->global_names = list_new();
    s->used_names = list_new();
}

static void leave_function(Sema *s)
{
    s->func = NULL;
    s->scope = s->globals;
}

/* Check a function body. If the end of the body can be reached and the
 * function must return a value, report "can end without returning". */
static void check_function(Sema *s, FuncDef *f)
{
    enter_function(s, f);
    if (check_block(s, f->body) && f->type->kind != TY_NONE && f->type->kind != TY_ERROR)
        diag_error(f->loc, "'%s' can end without returning %s", f->name, type_text(f->type));
    leave_function(s);
}

/* self.name = value, or self.name: type = value, in __init__. */
/* Declare the field of a self.x = value in __init__, taking its type from
 * the written annotation or from the value. */
static void infer_field(Sema *s, ClassDef *cls, Stmt *st)
{
    const char *name = st->assign.target->attr.name;
    Loc loc = st->assign.target->loc;
    const Symbol *old = scope_find(cls->scope, name);
    Symbol *field;
    Type *type;

    if (st->assign.annotation) {
        type = resolve_type(s, st->assign.annotation);
        if (old) {
            if (old->kind != SYM_FIELD || !type_equal(old->type, type))
                diag_error(loc, "'%s' is already defined in class '%s' on line %d", name,
                           cls->name, old->loc.line);
            return;
        }
    } else {
        int mark = diag_mark(), errors = diag_error_count();

        if (old)
            return;
        /* Globals and locals are not known yet. If the value needs them, ask
         * for the type instead of showing a confusing "not defined". */
        st->assign.value = check_value(s, st->assign.value, NULL);
        type = st->assign.value->type;
        if (diag_error_count() > errors || type->kind == TY_NONE || type->kind == TY_ERROR) {
            diag_rewind(mark);
            diag_error(loc, "cannot tell the type of field '%s', write 'self.%s: <type> = ...'",
                       name, name);
            type = st->assign.value->type = &type_error;
        }
    }
    field = scope_define(cls->scope, name, SYM_FIELD, type, loc);
    field->assigned = true;
    list_add(cls->fields, field);
}

/* Find every self.x = ... in a block of __init__, including nested blocks. */
static void infer_fields_in(Sema *s, ClassDef *cls, const List *stmts)
{
    for (int i = 0; stmts && i < stmts->count; i++) {
        Stmt *st = stmts->items[i];
        switch (st->kind) {
        case ST_ASSIGN:
            if (is_self_field(st->assign.target))
                infer_field(s, cls, st);
            break;
        case ST_IF:
            infer_fields_in(s, cls, st->if_.then);
            infer_fields_in(s, cls, st->if_.otherwise);
            break;
        case ST_WHILE: infer_fields_in(s, cls, st->while_.body); break;
        case ST_FOR:   infer_fields_in(s, cls, st->for_.body); break;
        default: break;
        }
    }
}

/* PASS 2: the fields that each class's __init__ creates. */
void infer_fields(Sema *s)
{
    for (int i = 0; i < s->program->classes->count; i++) {
        ClassDef *cls = s->program->classes->items[i];
        if (cls->init) {
            enter_function(s, cls->init);
            infer_fields_in(s, cls, cls->init->body);
            leave_function(s);
        }
    }
}

/* PASS 3: the top-level statements, in order. This gives the global
 * variables their types. */
void check_module(Sema *s)
{
    const List *body = s->program->body;

    for (int i = 0; i < body->count; i++) {
        Stmt *st = body->items[i];
        s->order = i;
        if (st->kind != ST_IMPORT && st->kind != ST_FUNC && st->kind != ST_CLASS)
            check_stmt(s, st);
    }
}

/* PASS 4: the body of every method and function. Done last, because a
 * function can use any global variable. */
void check_functions(Sema *s)
{
    for (int i = 0; i < s->program->classes->count; i++) {
        const ClassDef *cls = s->program->classes->items[i];
        for (int j = 0; j < cls->methods->count; j++)
            check_function(s, cls->methods->items[j]);
    }
    for (int i = 0; i < s->program->funcs->count; i++)
        check_function(s, s->program->funcs->items[i]);
}
