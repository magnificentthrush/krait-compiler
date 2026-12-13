/* Optimizer: reads three-address code and writes better three-address code
 * in the same format (tac.h), so the x86 back end works with or without it.
 *
 * Inside each basic block:
 *   - constant propagation and copy propagation
 *   - constant folding, with Python's rules for //, % and **
 *   - algebraic simplification: x + 0, x * 1, x * 2, x ** 2, ...
 *   - common subexpression elimination, also for loads of the same field
 *   - a second "check x" for the same x is dropped
 *
 * Over the whole function:
 *   - unreachable code elimination, from the control-flow graph
 *   - jump cleanup: jumps to the next line, jumps to jumps, unused labels
 *   - dead code elimination, from liveness of temps and local variables
 *
 * The passes repeat until nothing changes. A call can change any global
 * variable and any object or list, so what is known about those is forgotten
 * at every call.
 */
#include "tac.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* An instruction that a pass deleted. compact() removes them. */
#define DELETED (-1)

static void delete(TacInstr *in)
{
    in->op = TAC_LABEL;
    in->label = DELETED;
}

static bool is_deleted(const TacInstr *in)
{
    return in->op == TAC_LABEL && in->label == DELETED;
}

static void compact(TacFunc *f)
{
    int n = 0;

    for (int i = 0; i < f->code->count; i++)
        if (!is_deleted(f->code->items[i]))
            f->code->items[n++] = f->code->items[i];
    f->code->count = n;
}

static void make_copy(TacInstr *in, Operand value)
{
    in->op = TAC_COPY;
    in->a = value;
    in->b = (Operand){0};
}

static bool is_global(Operand o)
{
    return o.kind == OPD_VAR && o.var->kind == SYM_GLOBAL;
}

static bool is_place(Operand o)
{
    return o.kind == OPD_TEMP || o.kind == OPD_VAR;
}

static bool ends_block(const TacInstr *in)
{
    return in->op == TAC_GOTO || in->op == TAC_IF || in->op == TAC_IF_FALSE ||
           in->op == TAC_RETURN;
}

/* ---- constant folding ---------------------------------------------------- */

static long long wrap32(long long v)
{
    return (long long)(int)(unsigned int)(unsigned long long)v;
}

static bool is_int(Operand o, long long v)
{
    return o.kind == OPD_INT && o.int_val == v;
}

static bool is_float(Operand o, double v)
{
    return o.kind == OPD_FLOAT && o.float_val == v;
}

/* Python's divmod for floats, as CPython computes it. */
static void float_divmod(double a, double b, double *floordiv, double *mod)
{
    double m = fmod(a, b), div = (a - m) / b;

    if (m != 0) {
        if ((b < 0) != (m < 0)) {
            m += b;
            div -= 1.0;
        }
    } else {
        m = copysign(0.0, b);
    }
    if (div != 0) {
        double f = floor(div);
        if (div - f > 0.5)
            f += 1.0;
        div = f;
    } else {
        div = copysign(0.0, a / b);
    }
    *floordiv = div;
    *mod = m;
}

static bool fold_int(TacOp op, long long a, long long b, long long *r)
{
    switch (op) {
    case TAC_ADD: *r = wrap32(a + b); return true;
    case TAC_SUB: *r = wrap32(a - b); return true;
    case TAC_MUL: *r = wrap32(a * b); return true;
    case TAC_FLOORDIV:
    case TAC_MOD: {
        long long q, m;
        if (b == 0)
            return false;       /* stays a runtime error */
        q = a / b;
        m = a % b;
        if (m != 0 && ((m < 0) != (b < 0))) {     /* round toward negative infinity */
            q -= 1;
            m += b;
        }
        *r = wrap32(op == TAC_FLOORDIV ? q : m);
        return true;
    }
    case TAC_POW: {
        long long result = 1;
        if (b < 0 || b > 1000)
            return false;
        for (long long i = 0; i < b; i++)
            result = wrap32(result * a);
        *r = result;
        return true;
    }
    case TAC_EQ: *r = a == b; return true;
    case TAC_NE: *r = a != b; return true;
    case TAC_LT: *r = a < b; return true;
    case TAC_LE: *r = a <= b; return true;
    case TAC_GT: *r = a > b; return true;
    case TAC_GE: *r = a >= b; return true;
    default:     return false;
    }
}

/* Folds only when the result is an ordinary number, so that nothing about
 * infinities, NaN or errors moves from run time to compile time. */
static bool fold_float(TacOp op, double a, double b, Operand *r)
{
    double v, fd, m;

    switch (op) {
    case TAC_ADD: v = a + b; break;
    case TAC_SUB: v = a - b; break;
    case TAC_MUL: v = a * b; break;
    case TAC_DIV:
        if (b == 0)
            return false;
        v = a / b;
        break;
    case TAC_FLOORDIV:
    case TAC_MOD:
        if (b == 0)
            return false;
        float_divmod(a, b, &fd, &m);
        v = op == TAC_FLOORDIV ? fd : m;
        break;
    case TAC_POW:
        if (a < 0 && b != floor(b))
            return false;       /* complex in Python */
        if (a == 0 && b < 0)
            return false;       /* ZeroDivisionError in Python */
        v = pow(a, b);
        break;
    case TAC_EQ: *r = opd_int(a == b); return true;
    case TAC_NE: *r = opd_int(a != b); return true;
    case TAC_LT: *r = opd_int(a < b); return true;
    case TAC_LE: *r = opd_int(a <= b); return true;
    case TAC_GT: *r = opd_int(a > b); return true;
    case TAC_GE: *r = opd_int(a >= b); return true;
    default:     return false;
    }
    if (!isfinite(v))
        return false;
    *r = opd_float(v);
    return true;
}

static bool fold(TacInstr *in)
{
    Operand a = in->a, b = in->b, r;
    long long v;

    if (tac_is_binary(in->op)) {
        if (a.kind == OPD_INT && b.kind == OPD_INT && fold_int(in->op, a.int_val, b.int_val, &v)) {
            make_copy(in, opd_int(v));
            return true;
        }
        if (a.kind == OPD_FLOAT && b.kind == OPD_FLOAT &&
            fold_float(in->op, a.float_val, b.float_val, &r)) {
            make_copy(in, r);
            return true;
        }
        if (a.kind == OPD_NULL && b.kind == OPD_NULL &&
            (in->op == TAC_EQ || in->op == TAC_NE)) {
            make_copy(in, opd_int(in->op == TAC_EQ));
            return true;
        }
        return false;
    }
    switch (in->op) {
    case TAC_NEG:
        if (a.kind == OPD_INT) {
            make_copy(in, opd_int(wrap32(-a.int_val)));
            return true;
        }
        if (a.kind == OPD_FLOAT) {
            make_copy(in, opd_float(-a.float_val));
            return true;
        }
        return false;
    case TAC_NOT:
        if (a.kind == OPD_INT) {
            make_copy(in, opd_int(!a.int_val));
            return true;
        }
        return false;
    case TAC_I2F:
        if (a.kind == OPD_INT) {
            make_copy(in, opd_float((double)a.int_val));
            return true;
        }
        return false;
    case TAC_F2I:
        if (a.kind == OPD_FLOAT && fabs(a.float_val) < 2147483648.0) {
            make_copy(in, opd_int((long long)a.float_val));
            return true;
        }
        return false;
    default:
        return false;
    }
}

/* ---- algebraic simplification -------------------------------------------- */

/* Rules that hold for every value of x. For float only those that are exact,
 * also for -0.0, infinities and NaN: x + 0.0 is not x when x is -0.0. */
static bool simplify(TacInstr *in)
{
    Operand a = in->a, b = in->b;
    bool integer = in->r.cls == TC_INT && a.cls == TC_INT;
    bool number = a.cls != TC_REF;

    if (!number)
        return false;
    switch (in->op) {
    case TAC_ADD:
        if (integer && is_int(b, 0)) { make_copy(in, a); return true; }
        if (integer && is_int(a, 0)) { make_copy(in, b); return true; }
        return false;
    case TAC_SUB:
        if (is_int(b, 0) || (is_float(b, 0) && !signbit(b.float_val))) {
            make_copy(in, a);
            return true;
        }
        if (integer && opd_equal(a, b) && is_place(a)) { make_copy(in, opd_int(0)); return true; }
        if (integer && is_int(a, 0)) {          /* 0 - x is -x */
            in->op = TAC_NEG;
            in->a = b;
            in->b = (Operand){0};
            return true;
        }
        return false;
    case TAC_MUL:
        if (is_int(b, 1) || is_float(b, 1)) { make_copy(in, a); return true; }
        if (is_int(a, 1) || is_float(a, 1)) { make_copy(in, b); return true; }
        if (integer && (is_int(a, 0) || is_int(b, 0))) { make_copy(in, opd_int(0)); return true; }
        if (is_int(b, 2) || is_float(b, 2)) {   /* x * 2 is x + x */
            in->op = TAC_ADD;
            in->b = a;
            return true;
        }
        if (is_int(a, 2) || is_float(a, 2)) {
            in->op = TAC_ADD;
            in->a = b;
            return true;
        }
        return false;
    case TAC_DIV:
        if (is_float(b, 1)) { make_copy(in, a); return true; }
        return false;
    case TAC_FLOORDIV:
        if (integer && is_int(b, 1)) { make_copy(in, a); return true; }
        return false;
    case TAC_MOD:
        if (integer && (is_int(b, 1) || is_int(b, -1))) { make_copy(in, opd_int(0)); return true; }
        return false;
    case TAC_POW:
        if (is_int(b, 1) || is_float(b, 1)) { make_copy(in, a); return true; }
        if (is_int(b, 0)) { make_copy(in, opd_int(1)); return true; }
        if (is_float(b, 0)) { make_copy(in, opd_float(1)); return true; }
        if (is_int(b, 2) || is_float(b, 2)) {   /* x ** 2 is x * x */
            in->op = TAC_MUL;
            in->b = a;
            return true;
        }
        return false;
    case TAC_EQ: case TAC_LE: case TAC_GE:
        if (integer && opd_equal(a, b) && is_place(a)) { make_copy(in, opd_int(1)); return true; }
        return false;
    case TAC_NE: case TAC_LT: case TAC_GT:
        if (integer && opd_equal(a, b) && is_place(a)) { make_copy(in, opd_int(0)); return true; }
        return false;
    default:
        return false;
    }
}

/* ---- inside a basic block ------------------------------------------------ */

/* What is known at one point of a block:
 *   facts     x holds the same as value (a constant, temp or variable)
 *   avail     r already holds "a op b", or the memory at a + offset
 *   checked   x has been checked and is not None */
typedef struct Fact { Operand key, value; } Fact;
typedef struct Avail { TacOp op; Operand a, b; int offset; Operand r; } Avail;

typedef struct Known {
    List *facts;        /* Fact */
    List *avail;        /* Avail */
    List *checked;      /* Operand */
} Known;

static void forget_all(Known *k)
{
    k->facts->count = k->avail->count = k->checked->count = 0;
}

static void drop(List *list, int i)
{
    list->items[i] = list->items[--list->count];
}

static Operand *lookup(Known *k, Operand o)
{
    for (int i = 0; i < k->facts->count; i++) {
        Fact *f = k->facts->items[i];
        if (opd_equal(f->key, o))
            return &f->value;
    }
    return NULL;
}

/* x gets a new value: forget everything that depends on x. */
static void forget(Known *k, Operand x)
{
    for (int i = k->facts->count - 1; i >= 0; i--) {
        Fact *f = k->facts->items[i];
        if (opd_equal(f->key, x) || opd_equal(f->value, x))
            drop(k->facts, i);
    }
    for (int i = k->avail->count - 1; i >= 0; i--) {
        Avail *a = k->avail->items[i];
        if (opd_equal(a->a, x) || opd_equal(a->b, x) || opd_equal(a->r, x))
            drop(k->avail, i);
    }
    for (int i = k->checked->count - 1; i >= 0; i--)
        if (opd_equal(*(Operand *)k->checked->items[i], x))
            drop(k->checked, i);
}

static void forget_memory(Known *k)
{
    for (int i = k->avail->count - 1; i >= 0; i--)
        if (((Avail *)k->avail->items[i])->op == TAC_LOAD)
            drop(k->avail, i);
}

/* After a call: globals and memory may have changed. */
static void forget_globals(Known *k)
{
    for (int i = k->facts->count - 1; i >= 0; i--) {
        Fact *f = k->facts->items[i];
        if (is_global(f->key) || is_global(f->value))
            drop(k->facts, i);
    }
    for (int i = k->avail->count - 1; i >= 0; i--) {
        Avail *a = k->avail->items[i];
        if (is_global(a->a) || is_global(a->b) || is_global(a->r))
            drop(k->avail, i);
    }
    for (int i = k->checked->count - 1; i >= 0; i--)
        if (is_global(*(Operand *)k->checked->items[i]))
            drop(k->checked, i);
    forget_memory(k);
}

static bool is_checked(Known *k, Operand x)
{
    for (int i = 0; i < k->checked->count; i++)
        if (opd_equal(*(Operand *)k->checked->items[i], x))
            return true;
    return false;
}

static void add_checked(Known *k, Operand x)
{
    Operand *o = xalloc(sizeof(Operand));
    *o = x;
    list_add(k->checked, o);
}

static bool commutative(TacOp op)
{
    return op == TAC_ADD || op == TAC_MUL || op == TAC_EQ || op == TAC_NE;
}

static bool is_pure_value(const TacInstr *in)
{
    return (tac_is_binary(in->op) || in->op == TAC_NEG || in->op == TAC_NOT ||
            in->op == TAC_I2F || in->op == TAC_F2I || in->op == TAC_LOAD) && !tac_has_effect(in);
}

static Avail *find_avail(Known *k, const TacInstr *in)
{
    for (int i = 0; i < k->avail->count; i++) {
        Avail *a = k->avail->items[i];
        if (a->op != in->op || a->offset != in->offset)
            continue;
        if (opd_equal(a->a, in->a) && opd_equal(a->b, in->b))
            return a;
        if (commutative(in->op) && opd_equal(a->a, in->b) && opd_equal(a->b, in->a))
            return a;
    }
    return NULL;
}

static void add_avail(Known *k, TacOp op, Operand a, Operand b, int offset, Operand r)
{
    Avail *v = xalloc(sizeof(Avail));
    v->op = op;
    v->a = a;
    v->b = b;
    v->offset = offset;
    v->r = r;
    list_add(k->avail, v);
}

static bool substitute(Known *k, Operand *o)
{
    Operand *value;

    if (!is_place(*o) || !(value = lookup(k, *o)))
        return false;
    *o = *value;
    return true;
}

static bool optimize_instr(Known *k, TacInstr *in)
{
    bool changed = false;
    Operand *uses[2], *def;
    int n = tac_uses(in, uses);

    for (int i = 0; i < n; i++)
        changed |= substitute(k, uses[i]);

    /* Conditional jumps on a known value. */
    if ((in->op == TAC_IF || in->op == TAC_IF_FALSE) && in->a.kind == OPD_INT) {
        if ((in->a.int_val != 0) == (in->op == TAC_IF))
            in->op = TAC_GOTO, in->a = (Operand){0};
        else
            delete(in);
        return true;
    }
    if (in->op == TAC_CHECK) {
        if (is_checked(k, in->a)) {
            delete(in);
            return true;
        }
        add_checked(k, in->a);
        return changed;
    }

    while (fold(in) || simplify(in))
        changed = true;
    if (is_pure_value(in)) {
        Avail *same = find_avail(k, in);
        if (same && !opd_equal(same->r, in->r)) {
            make_copy(in, same->r);
            changed = true;
        }
    }

    def = tac_def(in);
    if (def) {
        Operand r = *def;
        if (in->op == TAC_COPY && opd_equal(in->a, r)) {    /* x = x */
            delete(in);
            return true;
        }
        forget(k, r);
        if (in->op == TAC_COPY) {
            Fact *f = xalloc(sizeof(Fact));
            f->key = r;
            f->value = in->a;
            list_add(k->facts, f);
        } else if (is_pure_value(in) && !opd_equal(in->a, r) && !opd_equal(in->b, r)) {
            add_avail(k, in->op, in->a, in->b, in->offset, r);
        }
    }
    if (in->op == TAC_CALL) {
        forget_globals(k);
        if (in->runtime && strcmp(in->runtime, "krait_new") == 0)
            add_checked(k, in->r);             /* a new object is never None */
    }
    if (in->op == TAC_STORE) {
        forget_memory(k);
        /* a load of the same place gives back what was stored */
        if (is_place(in->a) && in->b.kind != OPD_NONE)
            add_avail(k, TAC_LOAD, in->a, (Operand){0}, in->offset, in->b);
    }
    return changed;
}

static bool optimize_blocks(TacFunc *f)
{
    Known k = {list_new(), list_new(), list_new()};
    bool changed = false;

    for (int i = 0; i < f->code->count; i++) {
        TacInstr *in = f->code->items[i];
        if (in->op == TAC_LABEL) {
            forget_all(&k);
            continue;
        }
        changed |= optimize_instr(&k, in);
        if (ends_block(in))
            forget_all(&k);
    }
    compact(f);
    return changed;
}

/* ---- control-flow graph -------------------------------------------------- */

typedef struct Block {
    int first, last;        /* instructions first .. last - 1 */
    int succ[2], nsucc;
} Block;

typedef struct Graph {
    Block *blocks;
    int count;
} Graph;

static Graph build_graph(const TacFunc *f, int label_count)
{
    Graph g = {xalloc((f->code->count + 1) * sizeof(Block)), 0};
    int *block_of_label = xalloc((label_count + 1) * sizeof(int));
    int n = f->code->count;

    for (int i = 0; i < n;) {
        Block *b = &g.blocks[g.count];
        b->first = i;
        do {
            TacInstr *in = f->code->items[i];
            if (in->op == TAC_LABEL)
                block_of_label[in->label] = g.count;
            i++;
            if (ends_block(in))
                break;
        } while (i < n && ((TacInstr *)f->code->items[i])->op != TAC_LABEL);
        b->last = i;
        g.count++;
        /* a block holds its labels at the start, so keep reading labels into it */
    }
    for (int i = 0; i < g.count; i++) {
        Block *b = &g.blocks[i];
        TacInstr *end = f->code->items[b->last - 1];
        b->nsucc = 0;
        if (end->op == TAC_GOTO || end->op == TAC_IF || end->op == TAC_IF_FALSE)
            b->succ[b->nsucc++] = block_of_label[end->label];
        if (end->op != TAC_GOTO && end->op != TAC_RETURN && i + 1 < g.count)
            b->succ[b->nsucc++] = i + 1;
    }
    return g;
}

static bool remove_unreachable(TacFunc *f, int label_count)
{
    Graph g = build_graph(f, label_count);
    bool *seen = xalloc((g.count + 1) * sizeof(bool));
    int *stack = xalloc((g.count + 1) * sizeof(int)), top = 0;
    bool changed = false;

    if (g.count == 0)
        return false;
    stack[top++] = 0;
    seen[0] = true;
    while (top > 0) {
        Block *b = &g.blocks[stack[--top]];
        for (int s = 0; s < b->nsucc; s++)
            if (!seen[b->succ[s]]) {
                seen[b->succ[s]] = true;
                stack[top++] = b->succ[s];
            }
    }
    for (int i = 0; i < g.count; i++)
        if (!seen[i])
            for (int j = g.blocks[i].first; j < g.blocks[i].last; j++) {
                delete(f->code->items[j]);
                changed = true;
            }
    compact(f);
    return changed;
}

/* ---- jumps --------------------------------------------------------------- */

static int find_label(const TacFunc *f, int label)
{
    for (int i = 0; i < f->code->count; i++) {
        const TacInstr *in = f->code->items[i];
        if (in->op == TAC_LABEL && in->label == label)
            return i;
    }
    return -1;
}

/* The first instruction at or after i that is not a label. */
static int skip_labels(const TacFunc *f, int i)
{
    while (i < f->code->count && ((TacInstr *)f->code->items[i])->op == TAC_LABEL)
        i++;
    return i;
}

/* Is label among the labels that start at position i? */
static bool label_at(const TacFunc *f, int i, int label)
{
    for (; i < f->code->count; i++) {
        const TacInstr *in = f->code->items[i];
        if (in->op != TAC_LABEL)
            return false;
        if (in->label == label)
            return true;
    }
    return false;
}

static bool is_jump(const TacInstr *in)
{
    return in->op == TAC_GOTO || in->op == TAC_IF || in->op == TAC_IF_FALSE;
}

static bool clean_jumps(TacFunc *f, int label_count)
{
    bool changed = false;
    bool *used = xalloc((label_count + 1) * sizeof(bool));

    for (int i = 0; i < f->code->count; i++) {
        TacInstr *in = f->code->items[i];
        if (!is_jump(in))
            continue;

        /* goto L1 ... L1: goto L2   becomes   goto L2 */
        for (int hops = 0; hops < 10; hops++) {
            int at = find_label(f, in->label), next = at < 0 ? -1 : skip_labels(f, at);
            TacInstr *target = next >= 0 && next < f->code->count ? f->code->items[next] : NULL;
            if (!target || target->op != TAC_GOTO || target->label == in->label)
                break;
            in->label = target->label;
            changed = true;
        }
        /* a jump to the very next line */
        if (label_at(f, i + 1, in->label)) {
            delete(in);
            changed = true;
            continue;
        }
        /* ifFalse t goto L1; goto L2; L1:   becomes   if t goto L2; L1: */
        if (in->op != TAC_GOTO && i + 1 < f->code->count) {
            TacInstr *next = f->code->items[i + 1];
            if (next->op == TAC_GOTO && label_at(f, i + 2, in->label)) {
                in->op = in->op == TAC_IF ? TAC_IF_FALSE : TAC_IF;
                in->label = next->label;
                delete(next);
                changed = true;
            }
        }
    }
    compact(f);

    for (int i = 0; i < f->code->count; i++) {
        TacInstr *in = f->code->items[i];
        if (is_jump(in))
            used[in->label] = true;
    }
    for (int i = 0; i < f->code->count; i++) {
        TacInstr *in = f->code->items[i];
        if (in->op == TAC_LABEL && !used[in->label]) {
            delete(in);
            changed = true;
        }
    }
    compact(f);
    return changed;
}

/* ---- dead code ----------------------------------------------------------- */

/* Liveness is tracked for temps and for the function's own variables, which
 * get the numbers after the temps. Globals are always taken to be live: other
 * functions and the end of the program can read them. */
typedef struct Slots {
    const TacFunc *f;
    int count;
    List *vars;             /* Symbol, numbered temp_count + 1 + index */
} Slots;

static int slot(const Slots *s, Operand o)
{
    if (o.kind == OPD_TEMP)
        return o.temp;
    if (o.kind == OPD_VAR && (o.var->kind == SYM_LOCAL || o.var->kind == SYM_PARAM))
        for (int i = 0; i < s->vars->count; i++)
            if (s->vars->items[i] == o.var)
                return s->f->temp_count + 1 + i;
    return -1;
}

static bool remove_dead(TacFunc *f, int label_count)
{
    Graph g = build_graph(f, label_count);
    Slots s = {f, 0, list_new()};
    bool **live_in, changed = false, again = true;

    if (f->def)
        for (int i = 0; i < f->def->scope->symbols->count; i++) {
            Symbol *sym = f->def->scope->symbols->items[i];
            if (sym->kind == SYM_LOCAL || sym->kind == SYM_PARAM)
                list_add(s.vars, sym);
        }
    s.count = f->temp_count + 1 + s.vars->count;
    live_in = xalloc((g.count + 1) * sizeof(bool *));
    for (int i = 0; i < g.count; i++)
        live_in[i] = xalloc(s.count);

    /* live in = used before set, plus live out minus set; repeat until stable */
    while (again) {
        again = false;
        for (int b = g.count - 1; b >= 0; b--) {
            bool *live = xalloc(s.count);
            Block *blk = &g.blocks[b];
            for (int k = 0; k < blk->nsucc; k++)
                for (int x = 0; x < s.count; x++)
                    live[x] |= live_in[blk->succ[k]][x];
            for (int i = blk->last - 1; i >= blk->first; i--) {
                TacInstr *in = f->code->items[i];
                Operand *uses[2], *def = tac_def(in);
                int n = tac_uses(in, uses), d = def ? slot(&s, *def) : -1;
                if (d >= 0)
                    live[d] = false;
                for (int u = 0; u < n; u++) {
                    int x = slot(&s, *uses[u]);
                    if (x >= 0)
                        live[x] = true;
                }
            }
            if (memcmp(live, live_in[b], s.count) != 0) {
                memcpy(live_in[b], live, s.count);
                again = true;
            }
        }
    }

    /* walk each block backwards and drop what is never read */
    for (int b = 0; b < g.count; b++) {
        bool *live = xalloc(s.count);
        Block *blk = &g.blocks[b];
        for (int k = 0; k < blk->nsucc; k++)
            for (int x = 0; x < s.count; x++)
                live[x] |= live_in[blk->succ[k]][x];
        for (int i = blk->last - 1; i >= blk->first; i--) {
            TacInstr *in = f->code->items[i];
            Operand *uses[2], *def = tac_def(in);
            int n, d = def ? slot(&s, *def) : -1;

            if (d >= 0 && !live[d]) {
                if (in->op == TAC_CALL) {
                    in->r = (Operand){0};       /* the call stays, its result goes */
                    changed = true;
                } else if (!tac_has_effect(in)) {
                    delete(in);
                    changed = true;
                    continue;
                }
            }
            def = tac_def(in);
            d = def ? slot(&s, *def) : -1;
            if (d >= 0)
                live[d] = false;
            n = tac_uses(in, uses);
            for (int u = 0; u < n; u++) {
                int x = slot(&s, *uses[u]);
                if (x >= 0)
                    live[x] = true;
            }
        }
    }
    compact(f);
    return changed;
}

/* ---- temps --------------------------------------------------------------- */

/* Number the temps that are left 1, 2, 3 ... in the order they appear. */
static void renumber_temps(TacFunc *f)
{
    int *map = xalloc((f->temp_count + 1) * sizeof(int)), next = 0;
    TacClass *classes = xalloc((f->temp_count + 1) * sizeof(TacClass));

    for (int i = 0; i < f->code->count; i++) {
        TacInstr *in = f->code->items[i];
        Operand *ops[3] = {&in->r, &in->a, &in->b};
        for (int j = 0; j < 3; j++)
            if (ops[j]->kind == OPD_TEMP) {
                int old = ops[j]->temp;
                if (!map[old]) {
                    map[old] = ++next;
                    classes[next] = f->temp_class[old];
                }
                ops[j]->temp = map[old];
            }
    }
    for (int t = 1; t <= next; t++)
        f->temp_class[t] = classes[t];
    f->temp_count = next;
}

/* ---- entry --------------------------------------------------------------- */

void tac_optimize(TacProgram *tac)
{
    for (int i = 0; i < tac->funcs->count; i++) {
        TacFunc *f = tac->funcs->items[i];
        bool changed = true;
        for (int round = 0; changed && round < 50; round++) {
            changed = false;
            changed |= optimize_blocks(f);
            changed |= remove_unreachable(f, tac->label_count);
            changed |= clean_jumps(f, tac->label_count);
            changed |= remove_dead(f, tac->label_count);
        }
        renumber_temps(f);
    }
}
