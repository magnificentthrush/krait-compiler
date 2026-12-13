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

static void unsupported(const char *what, Loc loc)
{
    fflush(stdout);
    fprintf(stderr, "krait: %d:%d: three-address code for %s is not finished yet\n",
            loc.line, loc.col, what);
    exit(3);
}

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

/* ---- expressions --------------------------------------------------------- */

static TacOp arith_op(Op op)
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

/* Jump to label when e is jump_if, otherwise fall through. "and", "or" and
 * "not" become jumps, so the right side of "and" / "or" only runs when the
 * left side does not decide. */
static void gen_cond(Gen *g, Expr *e, int label, bool jump_if)
{
    if (e->kind == EX_BOOL) {
        if (e->bool_val == jump_if)
            emit(g, TAC_GOTO)->label = label;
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
    emit(g, TAC_GOTO)->label = end;
    emit_label(g, is_false);
    emit_unary(g, TAC_COPY, r, opd_int(0));
    emit_label(g, end);
    return deliver(g, r, dst);
}

static Operand gen_binary(Gen *g, Expr *e, const Operand *dst)
{
    Operand a = gen_expr(g, e->binary.left, NULL);
    Operand b = gen_expr(g, e->binary.right, NULL);
    Operand r;

    if (e->binary.left->type->kind == TY_STR || e->binary.left->type->kind == TY_LIST)
        unsupported("strings and lists", e->loc);
    r = result(g, dst, tac_class(e->type));
    emit_binary(g, arith_op(e->binary.op), r, a, b);
    return r;
}

static Operand gen_compare(Gen *g, Expr *e, const Operand *dst)
{
    Operand a = gen_expr(g, e->binary.left, NULL);
    Operand b = gen_expr(g, e->binary.right, NULL);
    Operand r;

    if (e->binary.left->type->kind == TY_STR)
        unsupported("comparing strings", e->loc);
    r = result(g, dst, TC_INT);
    emit_binary(g, arith_op(e->binary.op), r, a, b);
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

/* The value of e. With dst, the value ends up in dst. Otherwise it may be a
 * new temp, a variable or a constant. */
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
    case EX_LIST:    unsupported("lists", e->loc); break;
    case EX_CALL:    unsupported("calls", e->loc); break;
    case EX_ATTR:    unsupported("objects", e->loc); break;
    case EX_INDEX:   unsupported("indexing", e->loc); break;
    }
    return opd_null();
}

/* ---- statements ---------------------------------------------------------- */

static void gen_assign(Gen *g, Stmt *st)
{
    Expr *target = st->assign.target;
    Operand var;

    if (!st->assign.value)          /* "x: int" only declares x */
        return;
    if (target->kind != EX_NAME)
        unsupported("objects and lists", st->loc);
    var = opd_var(target->name.sym);
    gen_expr(g, st->assign.value, &var);
}

static void gen_update(Gen *g, Stmt *st)
{
    Expr *target = st->update.target;
    Operand var, value;

    if (target->kind != EX_NAME || target->type->kind == TY_STR || target->type->kind == TY_LIST)
        unsupported("objects, strings and lists", st->loc);
    var = opd_var(target->name.sym);
    value = gen_expr(g, st->update.value, NULL);
    emit_binary(g, arith_op(st->update.op), var, var, value);
}

static void gen_if(Gen *g, Stmt *st)
{
    int otherwise = new_label(g);

    gen_cond(g, st->if_.cond, otherwise, false);
    gen_block(g, st->if_.then);
    if (st->if_.otherwise) {
        int end = new_label(g);
        emit(g, TAC_GOTO)->label = end;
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
    emit(g, TAC_GOTO)->label = top;
    emit_label(g, end);
}

/* A value that must not change while the loop runs: a constant or a temp. */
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
        emit(g, TAC_GOTO)->label = test;
        emit_label(g, down);
        emit_binary(g, TAC_GT, more, counter, stop);
        emit_label(g, test);
    }
    emit_jump(g, TAC_IF_FALSE, more, end);
    emit_unary(g, TAC_COPY, opd_var(st->for_.target->name.sym), counter);
    gen_loop_body(g, st->for_.body, next, end);
    emit_label(g, next);
    emit_binary(g, TAC_ADD, counter, counter, step);
    emit(g, TAC_GOTO)->label = top;
    emit_label(g, end);
}

static void gen_stmt(Gen *g, Stmt *st)
{
    switch (st->kind) {
    case ST_EXPR:
        if (st->expr->kind != EX_STR)       /* a docstring */
            gen_expr(g, st->expr, NULL);
        break;
    case ST_ASSIGN: gen_assign(g, st); break;
    case ST_UPDATE: gen_update(g, st); break;
    case ST_IF:     gen_if(g, st); break;
    case ST_WHILE:  gen_while(g, st); break;
    case ST_FOR:
        if (!st->for_.is_range)
            unsupported("looping over a list", st->loc);
        gen_for_range(g, st);
        break;
    case ST_BREAK:    emit(g, TAC_GOTO)->label = g->loop->break_label; break;
    case ST_CONTINUE: emit(g, TAC_GOTO)->label = g->loop->continue_label; break;
    case ST_RETURN:   unsupported("functions", st->loc); break;
    case ST_FUNC:     unsupported("functions", st->loc); break;
    case ST_CLASS:    unsupported("classes", st->loc); break;
    case ST_PASS:
    case ST_GLOBAL:
    case ST_IMPORT:
        break;
    }
}

static void gen_block(Gen *g, List *stmts)
{
    for (int i = 0; i < stmts->count; i++)
        gen_stmt(g, stmts->items[i]);
}

/* ---- program ------------------------------------------------------------- */

static TacFunc *new_func(const char *name, FuncDef *def)
{
    TacFunc *f = xalloc(sizeof(TacFunc));
    f->name = name;
    f->def = def;
    f->code = list_new();
    return f;
}

static void end_func(Gen *g)
{
    List *code = g->fn->code;

    if (code->count == 0 || ((TacInstr *)code->items[code->count - 1])->op != TAC_RETURN)
        emit(g, TAC_RETURN);
}

TacProgram *tac_generate(const Program *program)
{
    TacProgram *tac = xalloc(sizeof(TacProgram));
    Gen g = {.tac = tac};

    tac->program = program;
    tac->funcs = list_new();

    tac->main = g.fn = new_func("<main>", NULL);
    gen_block(&g, program->body);
    end_func(&g);
    list_add(tac->funcs, tac->main);
    return tac;
}
