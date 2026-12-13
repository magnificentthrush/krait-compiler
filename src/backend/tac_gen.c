/* Three-address code generation: walks the checked tree (docs/AST.md) and
 * produces the code described in tac.h. */
#include "tac.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "types.h"

typedef struct Loop {
    int continue_label, break_label;
    struct Loop *outer;
} Loop;

typedef struct Gen {
    TacProgram *tac;
    TacFunc *fn;
    Loop *loop;
} Gen;

static Operand gen_expr(Gen *g, Expr *e, const Operand *dst);
static void gen_block(Gen *g, List *stmts);

/* ---- emitting ------------------------------------------------------------ */

static TacInstr *emit(Gen *g, TacOp op)
{
    TacInstr *in = tac_instr(op);
    list_add(g->fn->code, in);
    return in;
}

static int new_label(Gen *g)
{
    return ++g->tac->label_count;
}

static void emit_label(Gen *g, int label)
{
    emit(g, TAC_LABEL)->label = label;
}

static void emit_goto(Gen *g, int label)
{
    emit(g, TAC_GOTO)->label = label;
}

static void emit_jump(Gen *g, TacOp op, Operand a, int label)
{
    TacInstr *in = emit(g, op);
    in->a = a;
    in->label = label;
}

static void emit_unary(Gen *g, TacOp op, Operand r, Operand a)
{
    TacInstr *in = emit(g, op);
    in->r = r;
    in->a = a;
}

static void emit_binary(Gen *g, TacOp op, Operand r, Operand a, Operand b)
{
    TacInstr *in = emit(g, op);
    in->r = r;
    in->a = a;
    in->b = b;
}

static void emit_load(Gen *g, Operand r, Operand address, int offset, const char *note)
{
    TacInstr *in = emit(g, TAC_LOAD);
    in->r = r;
    in->a = address;
    in->offset = offset;
    in->note = note;
}

static void emit_store(Gen *g, Operand address, int offset, Operand value, const char *note)
{
    TacInstr *in = emit(g, TAC_STORE);
    in->a = address;
    in->b = value;
    in->offset = offset;
    in->note = note;
}

static void emit_check(Gen *g, Operand object)
{
    emit(g, TAC_CHECK)->a = object;
}

/* Call a runtime function with up to two arguments; NULL r means no result. */
static void emit_runtime(Gen *g, const char *name, const Operand *r, int nargs, ...)
{
    va_list ap;
    TacInstr *in;

    va_start(ap, nargs);
    for (int i = 0; i < nargs; i++)
        emit(g, TAC_PARAM)->a = va_arg(ap, Operand);
    va_end(ap);
    in = emit(g, TAC_CALL);
    in->runtime = name;
    in->nargs = nargs;
    if (r)
        in->r = *r;
}

/* Where a result goes: the destination asked for, or a new temp. */
static Operand result(Gen *g, const Operand *dst, TacClass cls)
{
    return dst ? *dst : opd_temp(g->fn, cls);
}

/* Copy a value into dst, when one was asked for and it is not already there. */
static Operand deliver(Gen *g, Operand value, const Operand *dst)
{
    if (dst && !opd_equal(*dst, value)) {
        emit_unary(g, TAC_COPY, *dst, value);
        return *dst;
    }
    return value;
}

/* ---- order of evaluation ------------------------------------------------- */

/* Does evaluating e call a function? A call can change global variables. */
static bool has_call(const Expr *e)
{
    if (!e)
        return false;
    switch (e->kind) {
    case EX_CALL:
        return true;
    case EX_LIST:
        for (int i = 0; i < e->list.elems->count; i++)
            if (has_call(e->list.elems->items[i]))
                return true;
        return false;
    case EX_UNARY:   return has_call(e->unary.operand);
    case EX_BINARY:
    case EX_COMPARE:
    case EX_LOGICAL: return has_call(e->binary.left) || has_call(e->binary.right);
    case EX_ATTR:    return has_call(e->attr.object);
    case EX_INDEX:   return has_call(e->index.object) || has_call(e->index.index);
    case EX_CAST:    return has_call(e->cast.operand);
    default:         return false;
    }
}

/* Python reads a value before it evaluates what is to the right of it. When
 * a call comes later, a global variable is copied first, because the call
 * could change it. Locals cannot change that way. */
static Operand gen_operand(Gen *g, Expr *e, bool call_follows)
{
    Operand v = gen_expr(g, e, NULL);

    if (call_follows && v.kind == OPD_VAR && v.var->kind == SYM_GLOBAL) {
        Operand t = opd_temp(g->fn, v.cls);
        emit_unary(g, TAC_COPY, t, v);
        return t;
    }
    return v;
}

/* A value that must not change while a loop runs: a constant or a temp. */
static Operand gen_fixed(Gen *g, Expr *e)
{
    Operand v = gen_expr(g, e, NULL);

    if (v.kind == OPD_VAR) {
        Operand t = opd_temp(g->fn, v.cls);
        emit_unary(g, TAC_COPY, t, v);
        return t;
    }
    return v;
}

/* Evaluate expressions left to right, as Python does. */
static Operand *gen_values(Gen *g, Expr **exprs, int n)
{
    Operand *values = xalloc((n + 1) * sizeof(Operand));

    for (int i = 0; i < n; i++) {
        bool call_follows = false;
        for (int j = i + 1; j < n; j++)
            call_follows |= has_call(exprs[j]);
        values[i] = gen_operand(g, exprs[i], call_follows);
    }
    return values;
}

/* ---- operators ----------------------------------------------------------- */

static TacOp tac_op(Op op)
{
    switch (op) {
    case OP_ADD:      return TAC_ADD;
    case OP_SUB:      return TAC_SUB;
    case OP_MUL:      return TAC_MUL;
    case OP_DIV:      return TAC_DIV;
    case OP_FLOORDIV: return TAC_FLOORDIV;
    case OP_MOD:      return TAC_MOD;
    case OP_POW:      return TAC_POW;
    case OP_EQ:
    case OP_IS:       return TAC_EQ;
    case OP_NE:
    case OP_IS_NOT:   return TAC_NE;
    case OP_LT:       return TAC_LT;
    case OP_LE:       return TAC_LE;
    case OP_GT:       return TAC_GT;
    case OP_GE:       return TAC_GE;
    default:          return TAC_COPY;
    }
}

/* r = a op b, where a has the given type: numbers, str + str or list * int. */
static void gen_arith(Gen *g, Op op, const Type *type, Operand r, Operand a, Operand b)
{
    if (type->kind == TY_STR)
        emit_runtime(g, "krait_str_concat", &r, 2, a, b);
    else if (type->kind == TY_LIST)
        emit_runtime(g, "krait_list_repeat", &r, 2, a, b);
    else
        emit_binary(g, tac_op(op), r, a, b);
}

/* Jump to label when e is jump_if, otherwise fall through. "and", "or" and
 * "not" become jumps, so the right side of "and" / "or" only runs when the
 * left side does not decide. */
static void gen_cond(Gen *g, Expr *e, int label, bool jump_if)
{
    if (e->kind == EX_BOOL) {
        if (e->bool_val == jump_if)
            emit_goto(g, label);
        return;
    }
    if (e->kind == EX_UNARY && e->unary.op == OP_NOT) {
        gen_cond(g, e->unary.operand, label, !jump_if);
        return;
    }
    if (e->kind == EX_LOGICAL) {
        /* "a and b" is false as soon as a is false; "a or b" is true as soon as a is true. */
        bool decides = e->binary.op == OP_OR;
        if (jump_if == decides) {
            gen_cond(g, e->binary.left, label, jump_if);
            gen_cond(g, e->binary.right, label, jump_if);
        } else {
            int skip = new_label(g);
            gen_cond(g, e->binary.left, skip, decides);
            gen_cond(g, e->binary.right, label, jump_if);
            emit_label(g, skip);
        }
        return;
    }
    emit_jump(g, jump_if ? TAC_IF : TAC_IF_FALSE, gen_expr(g, e, NULL), label);
}

/* A bool value that needs jumps: r = 1 or r = 0. */
static Operand gen_bool_value(Gen *g, Expr *e, const Operand *dst)
{
    Operand r = opd_temp(g->fn, TC_INT);
    int is_false = new_label(g), end = new_label(g);

    gen_cond(g, e, is_false, false);
    emit_unary(g, TAC_COPY, r, opd_int(1));
    emit_goto(g, end);
    emit_label(g, is_false);
    emit_unary(g, TAC_COPY, r, opd_int(0));
    emit_label(g, end);
    return deliver(g, r, dst);
}

static Operand gen_binary(Gen *g, Expr *e, const Operand *dst)
{
    Operand a = gen_operand(g, e->binary.left, has_call(e->binary.right));
    Operand b = gen_expr(g, e->binary.right, NULL);
    Operand r = result(g, dst, tac_class(e->type));

    gen_arith(g, e->binary.op, e->binary.left->type, r, a, b);
    return r;
}

static Operand gen_compare(Gen *g, Expr *e, const Operand *dst)
{
    Operand a = gen_operand(g, e->binary.left, has_call(e->binary.right));
    Operand b = gen_expr(g, e->binary.right, NULL);
    Operand r;

    if (e->binary.left->type->kind == TY_STR) {     /* a < b becomes compare(a, b) < 0 */
        Operand order = opd_temp(g->fn, TC_INT);
        emit_runtime(g, "krait_str_compare", &order, 2, a, b);
        a = order;
        b = opd_int(0);
    }
    r = result(g, dst, TC_INT);
    emit_binary(g, tac_op(e->binary.op), r, a, b);
    return r;
}

static Operand gen_cast(Gen *g, Expr *e, const Operand *dst)
{
    Expr *operand = e->cast.operand;
    TypeKind from = operand->type->kind, to = e->type->kind;
    Operand a = gen_expr(g, operand, NULL), r;

    if (to == TY_BOOL) {
        if (from == TY_BOOL)
            return deliver(g, a, dst);
        if (from == TY_STR || from == TY_LIST) {     /* not empty */
            Operand n = opd_temp(g->fn, TC_INT);
            emit_runtime(g, from == TY_STR ? "krait_str_len" : "krait_list_len", &n, 1, a);
            a = n;
        }
        r = result(g, dst, TC_INT);
        emit_binary(g, TAC_NE, r, a,
                    from == TY_FLOAT ? opd_float(0) : from == TY_CLASS ? opd_null() : opd_int(0));
        return r;
    }
    if (to == TY_STR) {
        r = result(g, dst, TC_REF);
        emit_runtime(g, from == TY_INT ? "krait_str_from_int"
                        : from == TY_BOOL ? "krait_str_from_bool" : "krait_str_from_float",
                     &r, 1, a);
        return r;
    }
    if (from == TY_STR) {
        r = result(g, dst, tac_class(e->type));
        emit_runtime(g, to == TY_INT ? "krait_int_from_str" : "krait_float_from_str", &r, 1, a);
        return r;
    }
    if (to == TY_FLOAT && from != TY_FLOAT) {
        r = result(g, dst, TC_FLOAT);
        emit_unary(g, TAC_I2F, r, a);
        return r;
    }
    if (to == TY_INT && from == TY_FLOAT) {
        r = result(g, dst, TC_INT);
        emit_unary(g, TAC_F2I, r, a);
        return r;
    }
    return deliver(g, a, dst);      /* bool to int, or None to a class: same bits */
}

/* ---- lists and objects --------------------------------------------------- */

static char *field_note(const Expr *object, const Symbol *field)
{
    return format("%s.%s", object->type->cls->name, field->name);
}

/* The address of list[index]. */
static Operand gen_element(Gen *g, Operand list, Operand index)
{
    Operand address = opd_temp(g->fn, TC_REF);
    emit_runtime(g, "krait_list_at", &address, 2, list, index);
    return address;
}

static Operand gen_index(Gen *g, Expr *e, const Operand *dst)
{
    Operand object = gen_operand(g, e->index.object, has_call(e->index.index));
    Operand index = gen_expr(g, e->index.index, NULL);
    Operand r;

    if (e->index.object->type->kind == TY_STR) {
        r = result(g, dst, TC_REF);
        emit_runtime(g, "krait_str_index", &r, 2, object, index);
        return r;
    }
    object = gen_element(g, object, index);
    r = result(g, dst, tac_class(e->type));
    emit_load(g, r, object, 0, NULL);
    return r;
}

static Operand gen_attr(Gen *g, Expr *e, const Operand *dst)
{
    Operand object = gen_expr(g, e->attr.object, NULL);
    Operand r;

    emit_check(g, object);
    r = result(g, dst, tac_class(e->type));
    emit_load(g, r, object, e->attr.field->offset, field_note(e->attr.object, e->attr.field));
    return r;
}

/* The list is filled after it is made, so the result goes to a temp first:
 * the elements may still read the variable that will hold it. */
static Operand gen_list(Gen *g, Expr *e, const Operand *dst)
{
    Operand list = opd_temp(g->fn, TC_REF);

    emit_runtime(g, "krait_list_new", &list, 1, opd_int(type_size(e->type->elem)));
    for (int i = 0; i < e->list.elems->count; i++) {
        Operand value = gen_expr(g, e->list.elems->items[i], NULL);
        Operand address = opd_temp(g->fn, TC_REF);
        emit_runtime(g, "krait_list_push", &address, 1, list);
        emit_store(g, address, 0, value, NULL);
    }
    return deliver(g, list, dst);
}

/* Cls(args): see "Creating an object" in docs/AST.md. */
static Operand gen_new(Gen *g, Expr *e, const Operand *dst)
{
    ClassDef *cls = e->call.cls;
    List *args = e->call.args;
    Operand *values = gen_values(g, (Expr **)args->items, args->count);
    Operand object = opd_temp(g->fn, TC_REF);

    emit_runtime(g, "krait_new", &object, 1, opd_int(cls->scope->var_bytes));
    if (cls->is_struct) {           /* defaults are already among the arguments */
        for (int i = 0; i < cls->fields->count; i++) {
            Symbol *field = cls->fields->items[i];
            emit_store(g, object, field->offset, values[i], format("%s.%s", cls->name, field->name));
        }
        return deliver(g, object, dst);
    }
    for (int i = 0; i < cls->fields->count; i++) {
        Symbol *field = cls->fields->items[i];
        if (field->init) {
            Operand value = gen_expr(g, field->init, NULL);
            emit_store(g, object, field->offset, value, format("%s.%s", cls->name, field->name));
        }
    }
    if (cls->init) {
        TacInstr *call;
        emit(g, TAC_PARAM)->a = object;
        for (int i = 0; i < args->count; i++)
            emit(g, TAC_PARAM)->a = values[i];
        call = emit(g, TAC_CALL);
        call->func = cls->init;
        call->nargs = args->count + 1;
    }
    return deliver(g, object, dst);
}

/* ---- calls --------------------------------------------------------------- */

static const char *print_function(const Type *type)
{
    switch (type->kind) {
    case TY_INT:   return "krait_print_int";
    case TY_BOOL:  return "krait_print_bool";
    case TY_FLOAT: return "krait_print_float";
    default:       return "krait_print_str";
    }
}

static bool is_empty_text(const Expr *e)
{
    return e->kind == EX_STR && e->str_val[0] == '\0';
}

/* Python evaluates every argument before it prints anything. */
static void gen_print(Gen *g, Expr *e)
{
    List *args = e->call.args;
    int n = args->count;
    Expr **exprs = xalloc((n + 2) * sizeof(Expr *));
    Operand *values;

    for (int i = 0; i < n; i++)
        exprs[i] = args->items[i];
    exprs[n] = e->call.sep;
    exprs[n + 1] = e->call.end;
    values = gen_values(g, exprs, n + 2);

    for (int i = 0; i < n; i++) {
        if (i > 0 && !is_empty_text(e->call.sep))
            emit_runtime(g, "krait_print_str", NULL, 1, values[n]);
        emit_runtime(g, print_function(exprs[i]->type), NULL, 1, values[i]);
    }
    if (!is_empty_text(e->call.end))
        emit_runtime(g, "krait_print_str", NULL, 1, values[n + 1]);
}

/* min(a, b) is a unless b < a; max(a, b) is a unless b > a. abs(a) is a unless a < 0. */
static Operand gen_min_max_abs(Gen *g, Expr *e, const Operand *dst)
{
    List *args = e->call.args;
    Operand *values = gen_values(g, (Expr **)args->items, args->count);
    TacClass cls = tac_class(e->type);
    Operand r = opd_temp(g->fn, cls), test = opd_temp(g->fn, TC_INT);
    int keep = new_label(g);

    emit_unary(g, TAC_COPY, r, values[0]);
    if (e->call.builtin == BI_ABS) {
        emit_binary(g, TAC_LT, test, values[0], cls == TC_FLOAT ? opd_float(0) : opd_int(0));
        emit_jump(g, TAC_IF_FALSE, test, keep);
        emit_unary(g, TAC_NEG, r, values[0]);
    } else {
        emit_binary(g, e->call.builtin == BI_MIN ? TAC_LT : TAC_GT, test, values[1], values[0]);
        emit_jump(g, TAC_IF_FALSE, test, keep);
        emit_unary(g, TAC_COPY, r, values[1]);
    }
    emit_label(g, keep);
    return deliver(g, r, dst);
}

static Operand gen_builtin(Gen *g, Expr *e, const Operand *dst, bool want)
{
    List *args = e->call.args;
    Operand r = {0};

    switch (e->call.builtin) {
    case BI_PRINT:
        gen_print(g, e);
        return r;
    case BI_INPUT:
        if (args->count > 0)        /* the prompt */
            emit_runtime(g, "krait_print_str", NULL, 1, gen_expr(g, args->items[0], NULL));
        r = result(g, dst, TC_REF);
        emit_runtime(g, "krait_input", &r, 0);
        return r;
    case BI_LEN: {
        Expr *arg = args->items[0];
        Operand value = gen_expr(g, arg, NULL);
        r = result(g, dst, TC_INT);
        emit_runtime(g, arg->type->kind == TY_STR ? "krait_str_len" : "krait_list_len", &r, 1,
                     value);
        return r;
    }
    case BI_ABS:
    case BI_MIN:
    case BI_MAX:
        return gen_min_max_abs(g, e, dst);
    case BI_APPEND: {
        Operand list = gen_operand(g, e->call.self, has_call(args->items[0]));
        Operand value = gen_expr(g, args->items[0], NULL);
        Operand address = opd_temp(g->fn, TC_REF);
        emit_runtime(g, "krait_list_push", &address, 1, list);
        emit_store(g, address, 0, value, NULL);
        return r;
    }
    case BI_POP: {
        Operand list = gen_expr(g, e->call.self, NULL);
        Operand address = opd_temp(g->fn, TC_REF);
        emit_runtime(g, "krait_list_pop", &address, 1, list);
        if (!want)
            return r;
        r = result(g, dst, tac_class(e->type));
        emit_load(g, r, address, 0, NULL);
        return r;
    }
    default:                        /* int(), range() and the like are gone by now */
        return r;
    }
}

/* A function or method call. A method gets the object as its first argument. */
static Operand gen_user_call(Gen *g, Expr *e, const Operand *dst, bool want)
{
    List *args = e->call.args;
    bool method = e->call.kind == CALL_METHOD;
    int n = args->count + method;
    Expr **exprs = xalloc((n + 1) * sizeof(Expr *));
    Operand *values = xalloc((n + 1) * sizeof(Operand));
    TacInstr *call;

    if (method)
        exprs[0] = e->call.self;
    for (int i = 0; i < args->count; i++)
        exprs[i + method] = args->items[i];

    /* Left to right, like gen_values, but None.method() fails before the
     * arguments are evaluated. */
    for (int i = 0; i < n; i++) {
        bool call_follows = false;
        for (int j = i + 1; j < n; j++)
            call_follows |= has_call(exprs[j]);
        values[i] = gen_operand(g, exprs[i], call_follows);
        if (method && i == 0)
            emit_check(g, values[0]);
    }

    for (int i = 0; i < n; i++)
        emit(g, TAC_PARAM)->a = values[i];
    call = emit(g, TAC_CALL);
    call->func = e->call.func;
    call->nargs = n;
    if (want && e->type->kind != TY_NONE) {
        call->r = result(g, dst, tac_class(e->type));
        return call->r;
    }
    return (Operand){0};
}

static Operand gen_call(Gen *g, Expr *e, const Operand *dst, bool want)
{
    switch (e->call.kind) {
    case CALL_FUNCTION:
    case CALL_METHOD:      return gen_user_call(g, e, dst, want);
    case CALL_CONSTRUCTOR: return gen_new(g, e, dst);
    case CALL_BUILTIN:     return gen_builtin(g, e, dst, want);
    default:               return (Operand){0};
    }
}

/* ---- expressions --------------------------------------------------------- */

/* The value of e. With dst, the value ends up in dst. Otherwise it may be a
 * new temp, a variable or a constant. dst is only written by the last
 * instruction of the expression, after everything else has been read. */
static Operand gen_expr(Gen *g, Expr *e, const Operand *dst)
{
    Operand r;

    switch (e->kind) {
    case EX_INT:   return deliver(g, opd_int(e->int_val), dst);
    case EX_FLOAT: return deliver(g, opd_float(e->float_val), dst);
    case EX_BOOL:  return deliver(g, opd_int(e->bool_val), dst);
    case EX_STR:   return deliver(g, opd_str(e->str_val), dst);
    case EX_NONE:  return deliver(g, opd_null(), dst);
    case EX_NAME:  return deliver(g, opd_var(e->name.sym), dst);
    case EX_UNARY: {
        Operand a;
        if (e->unary.op == OP_NOT && e->unary.operand->kind == EX_LOGICAL)
            return gen_bool_value(g, e, dst);
        if (e->unary.op == OP_NEG && e->unary.operand->kind == EX_INT)    /* the literal -3 */
            return deliver(g, opd_int(-e->unary.operand->int_val), dst);
        if (e->unary.op == OP_NEG && e->unary.operand->kind == EX_FLOAT)
            return deliver(g, opd_float(-e->unary.operand->float_val), dst);
        a = gen_expr(g, e->unary.operand, NULL);
        r = result(g, dst, tac_class(e->type));
        emit_unary(g, e->unary.op == OP_NOT ? TAC_NOT : TAC_NEG, r, a);
        return r;
    }
    case EX_BINARY:  return gen_binary(g, e, dst);
    case EX_COMPARE: return gen_compare(g, e, dst);
    case EX_LOGICAL: return gen_bool_value(g, e, dst);
    case EX_CAST:    return gen_cast(g, e, dst);
    case EX_LIST:    return gen_list(g, e, dst);
    case EX_CALL:    return gen_call(g, e, dst, true);
    case EX_ATTR:    return gen_attr(g, e, dst);
    case EX_INDEX:   return gen_index(g, e, dst);
    }
    return opd_null();
}

/* ---- statements ---------------------------------------------------------- */

/* Python evaluates the value first, then the object and index of the target. */
static void gen_assign(Gen *g, Stmt *st)
{
    Expr *target = st->assign.target, *value = st->assign.value;

    if (!value)                     /* "x: int" only declares x */
        return;
    if (target->kind == EX_NAME) {
        Operand var = opd_var(target->name.sym);
        gen_expr(g, value, &var);
    } else if (target->kind == EX_ATTR) {
        Expr *object_expr = target->attr.object;
        Operand v = gen_operand(g, value, has_call(object_expr));
        Operand object = gen_expr(g, object_expr, NULL);
        emit_check(g, object);
        emit_store(g, object, target->attr.field->offset, v,
                   field_note(object_expr, target->attr.field));
    } else {
        Expr *list_expr = target->index.object, *index_expr = target->index.index;
        Operand v = gen_operand(g, value, has_call(list_expr) || has_call(index_expr));
        Operand list = gen_operand(g, list_expr, has_call(index_expr));
        Operand index = gen_expr(g, index_expr, NULL);
        emit_store(g, gen_element(g, list, index), 0, v, NULL);
    }
}

/* x op= value. The object and index of the target are evaluated once. */
static void gen_update(Gen *g, Stmt *st)
{
    Expr *target = st->update.target, *value_expr = st->update.value;
    bool call_follows = has_call(value_expr);
    TacClass cls = tac_class(target->type);
    Op op = st->update.op;

    if (target->kind == EX_NAME) {
        Operand var = opd_var(target->name.sym);
        Operand old = gen_operand(g, target, call_follows);
        Operand value = gen_expr(g, value_expr, NULL);
        gen_arith(g, op, target->type, var, old, value);
    } else if (target->kind == EX_ATTR) {
        Expr *object_expr = target->attr.object;
        Symbol *field = target->attr.field;
        char *note = field_note(object_expr, field);
        Operand object = gen_operand(g, object_expr, call_follows);
        Operand old = opd_temp(g->fn, cls), value, now = opd_temp(g->fn, cls);
        emit_check(g, object);
        emit_load(g, old, object, field->offset, note);
        value = gen_expr(g, value_expr, NULL);
        gen_arith(g, op, target->type, now, old, value);
        emit_store(g, object, field->offset, now, note);
    } else {
        Expr *list_expr = target->index.object, *index_expr = target->index.index;
        Operand list = gen_operand(g, list_expr, call_follows || has_call(index_expr));
        Operand index = gen_operand(g, index_expr, call_follows);
        Operand address = gen_element(g, list, index);
        Operand old = opd_temp(g->fn, cls), value, now = opd_temp(g->fn, cls);
        emit_load(g, old, address, 0, NULL);
        value = gen_expr(g, value_expr, NULL);
        gen_arith(g, op, target->type, now, old, value);
        if (call_follows)           /* the call may have moved the elements */
            address = gen_element(g, list, index);
        emit_store(g, address, 0, now, NULL);
    }
}

static void gen_if(Gen *g, Stmt *st)
{
    int otherwise = new_label(g);

    gen_cond(g, st->if_.cond, otherwise, false);
    gen_block(g, st->if_.then);
    if (st->if_.otherwise) {
        int end = new_label(g);
        emit_goto(g, end);
        emit_label(g, otherwise);
        gen_block(g, st->if_.otherwise);
        emit_label(g, end);
    } else {
        emit_label(g, otherwise);
    }
}

static void gen_loop_body(Gen *g, List *body, int continue_label, int break_label)
{
    Loop loop = {continue_label, break_label, g->loop};

    g->loop = &loop;
    gen_block(g, body);
    g->loop = loop.outer;
}

static void gen_while(Gen *g, Stmt *st)
{
    int top = new_label(g), end = new_label(g);

    emit_label(g, top);
    gen_cond(g, st->while_.cond, end, false);
    gen_loop_body(g, st->while_.body, top, end);
    emit_goto(g, top);
    emit_label(g, end);
}

/* for i in range(start, stop, step): a hidden counter runs the loop, and i
 * gets its value at the start of each round. */
static void gen_for_range(Gen *g, Stmt *st)
{
    Operand counter = opd_temp(g->fn, TC_INT);
    Operand stop, step, more = opd_temp(g->fn, TC_INT);
    int top = new_label(g), next = new_label(g), end = new_label(g);

    gen_expr(g, st->for_.start, &counter);
    stop = gen_fixed(g, st->for_.stop);
    step = gen_fixed(g, st->for_.step);

    emit_label(g, top);
    if (step.kind == OPD_INT) {
        emit_binary(g, step.int_val > 0 ? TAC_LT : TAC_GT, more, counter, stop);
    } else {                        /* the direction is only known when it runs */
        int down = new_label(g), test = new_label(g);
        Operand up = opd_temp(g->fn, TC_INT);
        emit_binary(g, TAC_GT, up, step, opd_int(0));
        emit_jump(g, TAC_IF_FALSE, up, down);
        emit_binary(g, TAC_LT, more, counter, stop);
        emit_goto(g, test);
        emit_label(g, down);
        emit_binary(g, TAC_GT, more, counter, stop);
        emit_label(g, test);
    }
    emit_jump(g, TAC_IF_FALSE, more, end);
    emit_unary(g, TAC_COPY, opd_var(st->for_.target->name.sym), counter);
    gen_loop_body(g, st->for_.body, next, end);
    emit_label(g, next);
    emit_binary(g, TAC_ADD, counter, counter, step);
    emit_goto(g, top);
    emit_label(g, end);
}

/* for x in items: the length is read again on every round, so elements
 * appended in the loop are visited too. */
static void gen_for_list(Gen *g, Stmt *st)
{
    Operand list = gen_fixed(g, st->for_.iterable);
    Operand index = opd_temp(g->fn, TC_INT), length = opd_temp(g->fn, TC_INT);
    Operand more = opd_temp(g->fn, TC_INT), var = opd_var(st->for_.target->name.sym);
    int top = new_label(g), next = new_label(g), end = new_label(g);

    emit_unary(g, TAC_COPY, index, opd_int(0));
    emit_label(g, top);
    emit_runtime(g, "krait_list_len", &length, 1, list);
    emit_binary(g, TAC_LT, more, index, length);
    emit_jump(g, TAC_IF_FALSE, more, end);
    emit_load(g, var, gen_element(g, list, index), 0, NULL);
    gen_loop_body(g, st->for_.body, next, end);
    emit_label(g, next);
    emit_binary(g, TAC_ADD, index, index, opd_int(1));
    emit_goto(g, top);
    emit_label(g, end);
}

static void gen_stmt(Gen *g, Stmt *st)
{
    switch (st->kind) {
    case ST_EXPR:
        if (st->expr->kind == EX_CALL)
            gen_call(g, st->expr, NULL, false);
        else if (st->expr->kind != EX_STR)      /* a lone string is a docstring */
            gen_expr(g, st->expr, NULL);
        break;
    case ST_ASSIGN: gen_assign(g, st); break;
    case ST_UPDATE: gen_update(g, st); break;
    case ST_IF:     gen_if(g, st); break;
    case ST_WHILE:  gen_while(g, st); break;
    case ST_FOR:
        if (st->for_.is_range)
            gen_for_range(g, st);
        else
            gen_for_list(g, st);
        break;
    case ST_BREAK:    emit_goto(g, g->loop->break_label); break;
    case ST_CONTINUE: emit_goto(g, g->loop->continue_label); break;
    case ST_RETURN: {
        Operand value = st->expr ? gen_expr(g, st->expr, NULL) : (Operand){0};
        emit(g, TAC_RETURN)->a = value;
        break;
    }
    case ST_PASS:
    case ST_GLOBAL:
    case ST_IMPORT:
    case ST_FUNC:                   /* generated on their own, see tac_generate */
    case ST_CLASS:
        break;
    }
}

static void gen_block(Gen *g, List *stmts)
{
    for (int i = 0; i < stmts->count; i++)
        gen_stmt(g, stmts->items[i]);
}

/* ---- program ------------------------------------------------------------- */

static TacFunc *gen_func(Gen *g, const char *name, FuncDef *def, List *body)
{
    TacFunc *f = xalloc(sizeof(TacFunc));
    List *code;

    f->name = name;
    f->def = def;
    f->code = list_new();
    g->fn = f;
    gen_block(g, body);
    code = f->code;
    if (code->count == 0 || ((TacInstr *)code->items[code->count - 1])->op != TAC_RETURN)
        emit(g, TAC_RETURN);
    list_add(g->tac->funcs, f);
    return f;
}

static int by_position(const void *a, const void *b)
{
    const FuncDef *x = *(FuncDef *const *)a, *y = *(FuncDef *const *)b;
    return x->loc.line != y->loc.line ? x->loc.line - y->loc.line : x->loc.col - y->loc.col;
}

TacProgram *tac_generate(const Program *program)
{
    TacProgram *tac = xalloc(sizeof(TacProgram));
    Gen g = {.tac = tac};
    List *funcs = list_new();

    tac->program = program;
    tac->funcs = list_new();

    for (int i = 0; i < program->funcs->count; i++)
        list_add(funcs, program->funcs->items[i]);
    for (int i = 0; i < program->classes->count; i++) {
        const ClassDef *cls = program->classes->items[i];
        for (int j = 0; j < cls->methods->count; j++)
            list_add(funcs, cls->methods->items[j]);
    }
    qsort(funcs->items, funcs->count, sizeof(void *), by_position);

    for (int i = 0; i < funcs->count; i++) {
        FuncDef *f = funcs->items[i];
        const char *name = f->owner ? format("%s.%s", f->owner->name, f->name) : f->name;
        gen_func(&g, name, f, f->body);
    }
    tac->main = gen_func(&g, "<main>", NULL, program->body);
    return tac;
}
