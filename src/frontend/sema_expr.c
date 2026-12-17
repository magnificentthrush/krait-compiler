/* Types of expressions. */
#include "sema_internal.h"

#include <limits.h>
#include <string.h>

/* Give an expression its type and return it. */
static Expr *typed(Expr *e, Type *type)
{
    e->type = type;
    return e;
}

/* Mark an expression as an error. The error type stops one mistake from
 * producing a chain of follow-up errors. */
static Expr *fail(Expr *e)
{
    return typed(e, &type_error);
}

static bool is_error(const Expr *e)
{
    return e->type->kind == TY_ERROR;
}

/* ---- conversions with error messages ------------------------------------- */

/* Check an expression that must give a value (not a call to a function
 * without a return type). */
Expr *check_value(Sema *s, Expr *e, Type *expected)
{
    e = check_expr(s, e, expected);
    if (e->type->kind == TY_NONE && e->kind == EX_CALL) {
        diag_error(e->loc, "this call does not return a value");
        fail(e);
    }
    return e;
}

/* Check an expression and convert it to the type needed there. Example of
 * the error: "argument 'h' of 'area' must be int, not str". */
Expr *check_as(Sema *s, Expr *e, Type *type, const char *what)
{
    Expr *converted;

    e = check_value(s, e, type);
    converted = convert(e, type);
    if (converted)
        return converted;
    diag_error(e->loc, "%s must be %s, not %s", what, type_text(type), type_text(e->type));
    return fail(e);
}

/* Python's truth test: zero, "", [] and None are false. */
static Expr *to_bool(Expr *e)
{
    switch (e->type->kind) {
    case TY_ERROR:
    case TY_BOOL:
        return e;
    case TY_NONE:
        diag_error(e->loc, "None cannot be used as a condition");
        return fail(e);
    default:
        if (e->kind == EX_INT) {        /* "while 1" is "while True" */
            bool value = e->int_val != 0;
            e->kind = EX_BOOL;
            e->bool_val = value;
            return typed(e, &type_bool);
        }
        return cast_to(e, &type_bool);
    }
}

/* A condition of if/while/not: any value, cast to bool. */
Expr *check_condition(Sema *s, Expr *e)
{
    return to_bool(check_value(s, e, NULL));
}

/* ---- names and literals -------------------------------------------------- */

/* Integer literal: must fit in 32 bits. */
static Expr *check_int(Expr *e)
{
    if (e->int_val > INT_MAX)
        diag_error(e->loc, "integer is too large for 32 bits");
    return typed(e, &type_int);
}

/* A variable name: find its symbol and take the symbol's type. */
static Expr *check_name(Sema *s, Expr *e)
{
    Symbol *sym;

    /* Allows the usual: if __name__ == "__main__": */
    if (strcmp(e->name.name, "__name__") == 0) {
        e->kind = EX_STR;
        e->str_val = "__main__";
        return typed(e, &type_str);
    }
    sym = lookup(s, e->name.name, e->loc);
    if (!sym)
        return fail(e);
    if (sym->kind == SYM_FUNC || sym->kind == SYM_BUILTIN || sym->kind == SYM_CLASS) {
        diag_error(e->loc, "'%s' is a %s, use it as '%s(...)'", sym->name,
                   sym->kind == SYM_CLASS ? "class" : "function", sym->name);
        return fail(e);
    }
    e->name.sym = sym;
    return typed(e, sym->type);
}

/* A list literal [a, b, c]: all elements must have one type. An empty list
 * needs a written type, because there is nothing to infer it from. */
static Expr *check_list(Sema *s, Expr *e, Type *expected)
{
    bool written = expected && expected->kind == TY_LIST;
    Type *elem = written ? expected->elem : NULL;
    List *items = e->list.elems;

    if (!elem && items->count == 0) {
        diag_error(e->loc, "an empty list needs a type, for example 'x: list[int] = []'");
        return fail(e);
    }
    for (int i = 0; i < items->count; i++) {
        Expr *item = check_value(s, items->items[i], elem);
        Expr *converted = item;

        if (!elem && item->type->kind == TY_NONE) {
            diag_error(item->loc, "a list that starts with None needs a type");
            fail(item);
        }
        if (!elem)
            elem = item->type;
        /* Without a written type, [1.5, 2] is more likely a mistake. */
        if (written || item->kind == EX_NONE)
            converted = convert(item, elem);
        else if (!is_error(item) && elem->kind != TY_ERROR && !type_equal(item->type, elem))
            converted = NULL;
        if (!converted) {
            diag_error(item->loc, "this list holds %s, not %s", type_text(elem),
                       type_text(item->type));
            converted = item;
        }
        items->items[i] = converted;
    }
    return typed(e, elem->kind == TY_ERROR ? elem : type_list(elem));
}

/* ---- operators ----------------------------------------------------------- */

static bool is_zero(const Expr *e)
{
    return (e->kind == EX_INT && e->int_val == 0) || (e->kind == EX_FLOAT && e->float_val == 0);
}

static bool is_negative_literal(const Expr *e)
{
    return e->kind == EX_UNARY && e->unary.op == OP_NEG && e->unary.operand->kind == EX_INT &&
           e->unary.operand->int_val > 0;
}

/* Result type of an arithmetic operator, as in Python: str + str is str;
 * / or any float operand gives float; otherwise int. Also reports division
 * by a literal zero. Returns NULL if the types cannot be used together. */
Type *arithmetic_type(Op op, const Type *left, const Expr *right, Type **operand)
{
    if (op == OP_ADD && left->kind == TY_STR && right->type->kind == TY_STR)
        return *operand = &type_str;
    if (!type_is_number(left) || !type_is_number(right->type))
        return NULL;
    if ((op == OP_DIV || op == OP_FLOORDIV || op == OP_MOD) && is_zero(right))
        diag_error(right->loc, "division by zero");

    if (op == OP_DIV || left->kind == TY_FLOAT || right->type->kind == TY_FLOAT ||
        (op == OP_POW && is_negative_literal(right)))       /* 2 ** -1 is 0.5 */
        return *operand = &type_float;
    return *operand = &type_int;
}

/* a + b, a * b ...: check both sides, find the result type, and convert both
 * sides to the operand type (which inserts the int -> float casts). */
static Expr *check_binary(Sema *s, Expr *e, Type *expected)
{
    Op op = e->binary.op;
    Expr *left = check_value(s, e->binary.left, op == OP_MUL ? expected : NULL);
    Expr *right = check_value(s, e->binary.right, NULL);
    Type *operand, *result;

    e->binary.left = left;
    e->binary.right = right;
    if (is_error(left) || is_error(right))
        return fail(e);

    if (op == OP_MUL && left->type->kind == TY_LIST) {      /* [0] * n */
        e->binary.right = check_as(s, right, &type_int, "the number of repeats");
        return typed(e, left->type);
    }
    result = arithmetic_type(op, left->type, right, &operand);
    if (!result) {
        bool text = op == OP_ADD && (left->type->kind == TY_STR || right->type->kind == TY_STR);
        diag_error(e->loc, "cannot use '%s' with %s and %s%s", op_text(op), type_text(left->type),
                   type_text(right->type), text ? ", convert with str() first" : "");
        return fail(e);
    }
    e->binary.left = convert(left, operand);
    e->binary.right = convert(right, operand);
    return typed(e, result);
}

/* -a, +a and not a. */
static Expr *check_unary(Sema *s, Expr *e)
{
    Expr *operand = e->unary.operand;

    if (e->unary.op == OP_NOT) {
        e->unary.operand = check_condition(s, operand);
        return is_error(e->unary.operand) ? fail(e) : typed(e, &type_bool);
    }
    if (e->unary.op == OP_NEG && operand->kind == EX_INT && operand->int_val == 2147483648LL) {
        e->kind = EX_INT;
        e->int_val = INT_MIN;
        return typed(e, &type_int);
    }
    operand = check_value(s, operand, NULL);
    if (is_error(operand))
        return fail(e);
    if (!type_is_number(operand->type)) {
        diag_error(e->loc, "'%s' needs a number, not %s", op_text(e->unary.op),
                   type_text(operand->type));
        return fail(e);
    }
    if (operand->type->kind == TY_BOOL)
        operand = convert(operand, &type_int);
    if (e->unary.op == OP_POS)
        return operand;
    e->unary.operand = operand;
    return typed(e, operand->type);
}

/* a and b, a or b: both sides must be bool. */
static Expr *check_logical(Sema *s, Expr *e)
{
    Expr *sides[2] = {e->binary.left, e->binary.right};

    for (int i = 0; i < 2; i++) {
        sides[i] = check_value(s, sides[i], NULL);
        /* In Python "a or b" gives back a or b itself. Only for bool is that
         * the same as a true/false answer. */
        if (!is_error(sides[i]) && sides[i]->type->kind != TY_BOOL) {
            diag_error(sides[i]->loc, "'%s' needs bool values, not %s", op_text(e->binary.op),
                       type_text(sides[i]->type));
            fail(sides[i]);
        }
    }
    e->binary.left = sides[0];
    e->binary.right = sides[1];
    return typed(e, &type_bool);
}

static bool is_object(const Expr *e)
{
    return e->type->kind == TY_CLASS || e->kind == EX_NONE;
}

/* a < b, a == b, a is None: two numbers, two strings, or 'is' with objects.
 * The result is always bool. */
static Expr *check_compare(Sema *s, Expr *e)
{
    Expr *left = e->binary.left = check_value(s, e->binary.left, NULL);
    Expr *right = e->binary.right = check_value(s, e->binary.right, NULL);
    TypeKind l = left->type->kind, r = right->type->kind;
    Op op = e->binary.op;
    bool identity = op == OP_IS || op == OP_IS_NOT;
    Type *operand = NULL;

    if (is_error(left) || is_error(right))
        return typed(e, &type_bool);

    if (identity) {
        if (is_object(left) && is_object(right) && (l == TY_CLASS || r == TY_CLASS))
            operand = l == TY_CLASS ? left->type : right->type;
    } else if (type_is_number(left->type) && type_is_number(right->type)) {
        if (l == TY_FLOAT || r == TY_FLOAT)
            operand = &type_float;
        else if (l == TY_BOOL && r == TY_BOOL && (op == OP_EQ || op == OP_NE))
            operand = &type_bool;
        else
            operand = &type_int;
    } else if (l == TY_STR && r == TY_STR) {
        operand = &type_str;
    }

    left = operand ? convert(left, operand) : NULL;
    right = operand ? convert(right, operand) : NULL;
    if (left && right) {
        e->binary.left = left;
        e->binary.right = right;
    } else {
        const char *hint = "";
        if (identity)
            hint = ", 'is' is only for objects of one class and None";
        else if (is_object(e->binary.left) || is_object(e->binary.right))
            hint = ", use 'is' for objects and None";
        diag_error(e->loc, "cannot compare %s with %s using '%s'%s",
                   type_text(e->binary.left->type), type_text(e->binary.right->type),
                   op_text(op), hint);
    }
    return typed(e, &type_bool);
}

/* ---- fields and elements ------------------------------------------------- */

/* p.x: p must be an object, and its class must have the field x. */
static Expr *check_attr(Sema *s, Expr *e)
{
    Expr *object = e->attr.object = check_value(s, e->attr.object, NULL);
    Symbol *member;

    if (is_error(object))
        return fail(e);
    if (object->type->kind != TY_CLASS) {
        diag_error(e->loc, "%s has no field '%s'", type_text(object->type), e->attr.name);
        return fail(e);
    }
    member = scope_find(object->type->cls->scope, e->attr.name);
    if (!member) {
        diag_error(e->loc, "class '%s' has no field '%s'", type_text(object->type), e->attr.name);
        return fail(e);
    }
    if (member->kind == SYM_METHOD) {
        diag_error(e->loc, "'%s' is a method, use it as '%s(...)'", member->name, member->name);
        return fail(e);
    }
    e->attr.field = member;
    return typed(e, member->type);
}

/* a[i]: i must be an int; a must be a list (gives an element) or a str. */
static Expr *check_index(Sema *s, Expr *e)
{
    Expr *object = e->index.object = check_value(s, e->index.object, NULL);

    e->index.index = check_as(s, e->index.index, &type_int, "an index");
    if (is_error(object))
        return fail(e);
    if (object->type->kind == TY_LIST)
        return typed(e, object->type->elem);
    if (object->type->kind == TY_STR)
        return typed(e, &type_str);
    diag_error(e->loc, "%s cannot be indexed", type_text(object->type));
    return fail(e);
}

/* ---- calls --------------------------------------------------------------- */

/* Check arguments that have nowhere to go, so their own errors still show. */
static void check_stray_args(Sema *s, Expr *e)
{
    for (int i = 0; i < e->call.args->count; i++)
        e->call.args->items[i] = check_expr(s, e->call.args->items[i], NULL);
}

/* Report a call with too few or too many arguments. */
static bool check_arg_count(Sema *s, Expr *e, const char *name, int min, int max)
{
    int given = e->call.args->count;

    if (given >= min && given <= max)
        return true;
    if (min == max)
        diag_error(e->loc, "'%s' takes %d argument%s, but %d given", name, max,
                   max == 1 ? "" : "s", given);
    else
        diag_error(e->loc, "'%s' takes %d to %d arguments, but %d given", name, min, max, given);
    check_stray_args(s, e);
    return false;
}

/* Arguments of a function or method. skip is 1 when params starts with self. */
static void check_params(Sema *s, Expr *e, const char *name, const List *params, int skip)
{
    int wanted = params->count > skip ? params->count - skip : 0;

    if (!check_arg_count(s, e, name, wanted, wanted))
        return;
    for (int i = 0; i < wanted; i++) {
        const Param *p = params->items[i + skip];
        e->call.args->items[i] = check_as(s, e->call.args->items[i], p->sym->type,
                                          format("argument '%s' of '%s'", p->name, name));
    }
}

/* The constructor of a struct takes one value per field. */
static void check_struct_args(Sema *s, Expr *e, const ClassDef *cls)
{
    List *args = e->call.args;
    int required = 0;

    for (int i = 0; i < cls->fields->count; i++)
        required += !((Symbol *)cls->fields->items[i])->init;
    if (!check_arg_count(s, e, cls->name, required, cls->fields->count))
        return;

    for (int i = 0; i < cls->fields->count; i++) {
        const Symbol *field = cls->fields->items[i];
        if (i < args->count) {
            args->items[i] = check_as(s, args->items[i], field->type,
                                      format("field '%s'", field->name));
        } else {                        /* use the default */
            Expr *copy = expr_new(EX_NONE, e->loc);
            *copy = *field->init;
            copy->loc = e->loc;
            list_add(args, copy);
        }
    }
}

/* Point(...) creates an object: a struct takes its fields, a class takes the
 * parameters of __init__ without self. */
static Expr *check_constructor(Sema *s, Expr *e, ClassDef *cls)
{
    e->call.kind = CALL_CONSTRUCTOR;
    e->call.cls = cls;
    if (cls->is_struct)
        check_struct_args(s, e, cls);
    else if (cls->init)
        check_params(s, e, cls->name, cls->init->params, 1);
    else
        check_arg_count(s, e, cls->name, 0, 0);
    return typed(e, type_class(cls));
}

/* Types that print and str() know how to write. */
static bool is_printable(const Type *t)
{
    return type_is_number(t) || t->kind == TY_STR;
}

static Expr *print_option(Sema *s, Expr *e, const char *name, const char *otherwise)
{
    Expr *value = NULL;

    for (int i = 0; i < e->call.keywords->count; i++) {
        Keyword *k = e->call.keywords->items[i];
        if (strcmp(k->name, name) != 0)
            continue;
        if (value)
            diag_error(k->loc, "'%s' is given twice", name);
        value = k->value = check_as(s, k->value, &type_str, format("'%s'", name));
    }
    if (!value) {
        value = typed(expr_new(EX_STR, e->loc), &type_str);
        value->str_val = otherwise;
    }
    return value;
}

/* print(a, b, sep=..., end=...): only int, float, bool and str can be printed. */
static Expr *check_print(Sema *s, Expr *e)
{
    for (int i = 0; i < e->call.args->count; i++) {
        Expr *arg = check_value(s, e->call.args->items[i], NULL);
        if (!is_error(arg) && !is_printable(arg->type))
            diag_error(arg->loc, "print cannot show %s, only int, float, bool and str",
                       type_text(arg->type));
        e->call.args->items[i] = arg;
    }
    for (int i = 0; i < e->call.keywords->count; i++) {
        const Keyword *k = e->call.keywords->items[i];
        if (strcmp(k->name, "sep") != 0 && strcmp(k->name, "end") != 0)
            diag_error(k->loc, "print has no option '%s'", k->name);
    }
    e->call.sep = print_option(s, e, "sep", " ");
    e->call.end = print_option(s, e, "end", "\n");
    return typed(e, &type_none);
}

/* int(x), float(x), str(x) and bool(x) become casts. */
static Expr *check_conversion(Expr *e, Expr *arg, Type *to)
{
    Expr *cast;

    if (to->kind == TY_BOOL)
        return to_bool(arg);
    if (!is_printable(arg->type)) {
        diag_error(arg->loc, "cannot convert %s to %s", type_text(arg->type), type_text(to));
        return fail(e);
    }
    if (type_equal(arg->type, to))
        return arg;
    cast = cast_to(arg, to);
    cast->loc = e->loc;
    return cast;
}

/* abs, min and max work on int or float, whichever fits every argument. */
static Expr *check_number_call(Expr *e, const char *name)
{
    List *args = e->call.args;
    Type *type = &type_int;

    for (int i = 0; i < args->count; i++) {
        const Expr *arg = args->items[i];
        if (!type_is_number(arg->type)) {
            diag_error(arg->loc, "%s needs numbers, not %s", name, type_text(arg->type));
            return fail(e);
        }
        if (arg->type->kind == TY_FLOAT)
            type = &type_float;
    }
    for (int i = 0; i < args->count; i++)
        args->items[i] = convert(args->items[i], type);
    return typed(e, type);
}

/* Calls to the built-in functions: input, len, abs, min, max, int, float,
 * str and bool. range is only allowed in a for loop. */
static Expr *check_builtin(Sema *s, Expr *e, const Symbol *sym)
{
    List *args = e->call.args;
    bool two = sym->builtin == BI_MIN || sym->builtin == BI_MAX;
    Expr *first;

    e->call.kind = CALL_BUILTIN;
    e->call.builtin = sym->builtin;
    if (sym->builtin == BI_PRINT)
        return check_print(s, e);
    if (sym->builtin == BI_RANGE) {
        diag_error(e->loc, "range can only be used in 'for x in range(...)'");
        check_stray_args(s, e);
        return fail(e);
    }
    if (!check_arg_count(s, e, sym->name, two ? 2 : sym->builtin == BI_INPUT ? 0 : 1, two ? 2 : 1))
        return fail(e);
    for (int i = 0; i < args->count; i++) {
        Expr *arg = args->items[i] = check_value(s, args->items[i], NULL);
        if (is_error(arg))
            return fail(e);
    }
    first = args->count > 0 ? args->items[0] : NULL;

    switch (sym->builtin) {
    case BI_INPUT:
        if (first)
            args->items[0] = check_as(s, first, &type_str, "the prompt");
        return typed(e, &type_str);
    case BI_LEN:
        if (first->type->kind != TY_LIST && first->type->kind != TY_STR) {
            diag_error(first->loc, "len needs a list or a str, not %s", type_text(first->type));
            return fail(e);
        }
        return typed(e, &type_int);
    case BI_ABS:
    case BI_MIN:
    case BI_MAX:
        return check_number_call(e, sym->name);
    default:
        return check_conversion(e, first, sym->type);
    }
}

/* The two list methods: append(x) and pop(). */
static Expr *check_list_method(Sema *s, Expr *e, Expr *list, const char *name)
{
    e->call.kind = CALL_BUILTIN;
    e->call.self = list;
    if (strcmp(name, "append") == 0) {
        e->call.builtin = BI_APPEND;
        if (check_arg_count(s, e, name, 1, 1))
            e->call.args->items[0] = check_as(s, e->call.args->items[0], list->type->elem,
                                              "the value to append");
        return typed(e, &type_none);
    }
    if (strcmp(name, "pop") == 0) {
        e->call.builtin = BI_POP;
        check_arg_count(s, e, name, 0, 0);
        return typed(e, list->type->elem);
    }
    diag_error(e->call.callee->loc, "a list has no method '%s', only append and pop", name);
    check_stray_args(s, e);
    return fail(e);
}

/* obj.method(args): find the method in the object's class. */
static Expr *check_method_call(Sema *s, Expr *e)
{
    Expr *callee = e->call.callee;
    Expr *object = callee->attr.object = check_value(s, callee->attr.object, NULL);
    const char *name = callee->attr.name;
    Symbol *member = NULL;

    if (object->type->kind == TY_LIST)
        return check_list_method(s, e, object, name);
    if (object->type->kind == TY_CLASS)
        member = scope_find(object->type->cls->scope, name);
    if (!member || member->kind != SYM_METHOD) {
        if (!is_error(object))
            diag_error(callee->loc, "%s has no method '%s'", type_text(object->type), name);
        check_stray_args(s, e);
        return fail(e);
    }
    e->call.kind = CALL_METHOD;
    e->call.self = object;
    e->call.func = member->func;
    check_params(s, e, name, member->func->params, 1);
    return typed(e, member->func->type);
}

/* Any call f(...): decide whether it is a function, a method, a constructor
 * or a built-in, and check its arguments. */
static Expr *check_call(Sema *s, Expr *e)
{
    Expr *callee = e->call.callee;
    Symbol *sym = callee->kind == EX_NAME ? lookup(s, callee->name.name, callee->loc) : NULL;

    if (e->call.keywords->count > 0 &&
        !(sym && sym->kind == SYM_BUILTIN && sym->builtin == BI_PRINT))
        diag_error(((Keyword *)e->call.keywords->items[0])->loc,
                   "keyword arguments only work with print");
    if (callee->kind == EX_ATTR)
        return check_method_call(s, e);

    if (sym && sym->kind == SYM_FUNC) {
        e->call.kind = CALL_FUNCTION;
        e->call.func = sym->func;
        check_params(s, e, sym->name, sym->func->params, 0);
        return typed(e, sym->func->type);
    }
    if (sym && sym->kind == SYM_CLASS)
        return check_constructor(s, e, sym->cls);
    if (sym && sym->kind == SYM_BUILTIN)
        return check_builtin(s, e, sym);

    if (sym)
        diag_error(callee->loc, "'%s' is a variable, not a function", sym->name);
    else if (callee->kind != EX_NAME)
        diag_error(callee->loc, "this cannot be called");
    check_stray_args(s, e);
    return fail(e);
}

/* ---- entry --------------------------------------------------------------- */

/* Entry point for expressions: give e its type, dispatching on its kind.
 * 'expected' is the type the context wants, used to type empty lists. */
Expr *check_expr(Sema *s, Expr *e, Type *expected)
{
    if (e->type)            /* already checked, while working out field types */
        return e;

    switch (e->kind) {
    case EX_INT:     return check_int(e);
    case EX_FLOAT:   return typed(e, &type_float);
    case EX_BOOL:    return typed(e, &type_bool);
    case EX_STR:     return typed(e, &type_str);
    case EX_NONE:    return typed(e, &type_none);
    case EX_NAME:    return check_name(s, e);
    case EX_LIST:    return check_list(s, e, expected);
    case EX_UNARY:   return check_unary(s, e);
    case EX_BINARY:  return check_binary(s, e, expected);
    case EX_COMPARE: return check_compare(s, e);
    case EX_LOGICAL: return check_logical(s, e);
    case EX_CALL:    return check_call(s, e);
    case EX_ATTR:    return check_attr(s, e);
    case EX_INDEX:   return check_index(s, e);
    case EX_CAST:    return e;
    }
    return e;
}
