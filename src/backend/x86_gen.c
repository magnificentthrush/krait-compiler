/* x86 code generation: three-address code to 32-bit x86 assembly, AT&T syntax,
 * for the GNU assembler in MinGW.
 *
 * Storage
 *   globals       one block, krait_globals, in .bss so it starts at zero
 *   parameters    8 + offset(%ebp), pushed by the caller (cdecl)
 *   locals        below %ebp, zeroed by the prologue
 *   temporaries   below the locals, 4 or 8 bytes each
 *   constants     strings and floats in .rdata
 *
 * Registers
 *   %eax holds the last int or reference result. A temporary that is used only
 *   later in the same basic block stays in %eax and is never written to the
 *   stack if nothing needs it there (see "the %eax cache" below).
 *   %ecx holds addresses for LOAD and STORE.
 *   %xmm0 and %xmm1 do float arithmetic (SSE2). Floats come back from a call in
 *   %st(0), as cdecl requires.
 *
 * Calls
 *   The PARAMs before a CALL are pushed last first, then the stack is popped by
 *   the caller. Runtime library functions are C functions, so their names get
 *   the "_" that gcc adds on Windows. Functions of the program are named
 *   "K.name" or "K.Class.method", which no C name can clash with.
 */
#include "x86.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define C_NAME "_"      /* gcc on Windows puts _ before C names */
#else
#define C_NAME ""
#endif

typedef struct Gen {
    StrBuf *out;
    const TacProgram *tac;
    List *strings;              /* const char *, .LS<index> */
    List *floats;               /* double *, .LF<index> */
    int local_labels;           /* .LK<n>, made by the generator itself */

    /* the function being generated */
    const TacFunc *func;
    int local_bytes;            /* locals are at offset - local_bytes from %ebp */
    int *temp_offset;           /* temp_offset[n]: where tn is, from %ebp */
    int *uses_left;             /* reads of tn not generated yet */
    bool *block_local;          /* tn is set once and read only later in the same block */

    /* the %eax cache: %eax holds the value of `cached` */
    Operand cached;             /* OPD_NONE when %eax holds nothing known */
    bool dirty;                 /* the value is not on the stack yet */
} Gen;

static void emit(Gen *g, const char *fmt, ...)
{
    char buf[512];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    sb_text(g->out, buf);
}

#define INS(...) (emit(g, "    "), emit(g, __VA_ARGS__), emit(g, "\n"))

/* ---- names and constants -------------------------------------------------- */

static const char *func_label(const char *name)
{
    return strcmp(name, "<main>") == 0 ? C_NAME "main" : format("K.%s", name);
}

static const char *callee_label(const Gen *g, const TacInstr *in)
{
    if (in->runtime)
        return format(C_NAME "%s", in->runtime);
    for (int i = 0; i < g->tac->funcs->count; i++) {
        const TacFunc *f = g->tac->funcs->items[i];
        if (f->def == in->func)
            return func_label(f->name);
    }
    fprintf(stderr, "krait: internal error: call of an unknown function\n");
    exit(2);
}

static int string_index(Gen *g, const char *text)
{
    for (int i = 0; i < g->strings->count; i++)
        if (strcmp(g->strings->items[i], text) == 0)
            return i;
    list_add(g->strings, (void *)text);
    return g->strings->count - 1;
}

static int float_index(Gen *g, double value)
{
    for (int i = 0; i < g->floats->count; i++)
        if (memcmp(g->floats->items[i], &value, sizeof value) == 0)
            return i;
    double *copy = xalloc(sizeof *copy);
    *copy = value;
    list_add(g->floats, copy);
    return g->floats->count - 1;
}

/* ---- operands ------------------------------------------------------------- */

/* Where a temp or variable lives, with `extra` bytes added: "-12(%ebp)". */
static const char *place(const Gen *g, Operand o, int extra)
{
    if (o.kind == OPD_TEMP)
        return format("%d(%%ebp)", g->temp_offset[o.temp] + extra);
    switch (o.var->kind) {
    case SYM_GLOBAL: return format("krait_globals+%d", o.var->offset + extra);
    case SYM_PARAM:  return format("%d(%%ebp)", 8 + o.var->offset + extra);
    default:         return format("%d(%%ebp)", o.var->offset - g->local_bytes + extra);
    }
}

/* An operand as an instruction argument: an immediate or a memory place. */
static const char *arg(Gen *g, Operand o, int extra)
{
    switch (o.kind) {
    case OPD_INT:   return format("$%d", (int)(unsigned)o.int_val);
    case OPD_NULL:  return "$0";
    case OPD_STR:   return format("$.LS%d", string_index(g, o.str_val));
    case OPD_FLOAT: return format(".LF%d+%d", float_index(g, o.float_val), extra);
    default:        return place(g, o, extra);
    }
}

static bool is_slot(Operand o)
{
    return o.kind == OPD_TEMP || o.kind == OPD_VAR;
}

/* ---- the %eax cache ------------------------------------------------------- */

static bool in_eax(const Gen *g, Operand o)
{
    return is_slot(o) && g->cached.kind != OPD_NONE && opd_equal(g->cached, o);
}

/* Write the cached value to its place if anything still reads it from there. */
static void spill(Gen *g)
{
    if (g->dirty && g->uses_left[g->cached.temp] > 0)
        INS("movl %%eax, %s", place(g, g->cached, 0));
    g->dirty = false;
}

static void forget(Gen *g)
{
    spill(g);
    g->cached.kind = OPD_NONE;
}

/* Before reading o from memory: make sure memory has its value. */
static void sync(Gen *g, Operand o)
{
    if (g->dirty && in_eax(g, o)) {
        INS("movl %%eax, %s", place(g, o, 0));
        g->dirty = false;
    }
}

static void load_eax(Gen *g, Operand o)
{
    if (in_eax(g, o))
        return;
    forget(g);
    INS("movl %s, %%eax", arg(g, o, 0));
    if (is_slot(o))
        g->cached = o;
}

/* Load o into %eax to change it there: o is saved first if it is read later. */
static void load_eax_to_change(Gen *g, Operand o)
{
    load_eax(g, o);
    spill(g);
}

/* %eax now holds the new value of r. Whatever %eax held before was saved by
 * spill() before %eax changed. */
static void result_in_eax(Gen *g, Operand r)
{
    if (g->dirty) {
        fprintf(stderr, "krait: internal error: t%d was lost from %%eax\n", g->cached.temp);
        exit(2);
    }
    g->cached = r;
    if (r.kind == OPD_TEMP && g->block_local[r.temp]) {
        g->dirty = true;
    } else {
        INS("movl %%eax, %s", place(g, r, 0));
        g->dirty = false;
    }
}

/* r gets a value without going through %eax. */
static void written_elsewhere(Gen *g, Operand r)
{
    if (in_eax(g, r)) {
        g->cached.kind = OPD_NONE;
        g->dirty = false;
    }
}

/* ---- instructions ----------------------------------------------------------- */

static void float_to_xmm(Gen *g, Operand o, const char *reg)
{
    INS("movsd %s, %s", arg(g, o, 0), reg);
}

static void push(Gen *g, Operand o)
{
    if (o.cls == TC_FLOAT) {
        INS("pushl %s", arg(g, o, 4));
        INS("pushl %s", arg(g, o, 0));
    } else if (in_eax(g, o)) {
        INS("pushl %%eax");
    } else {
        INS("pushl %s", arg(g, o, 0));
    }
}

/* r = name(a, b) for a runtime helper of the same class as a and b. */
static void helper_call(Gen *g, const char *name, Operand r, Operand a, Operand b)
{
    sync(g, a);
    sync(g, b);
    push(g, b);
    push(g, a);
    forget(g);
    INS("call " C_NAME "%s", name);
    INS("addl $%d, %%esp", 2 * tac_class_size(a.cls));
    if (r.cls == TC_FLOAT) {
        INS("fstpl %s", place(g, r, 0));
    } else {
        result_in_eax(g, r);
    }
}

static const char *int_set(TacOp op)
{
    switch (op) {
    case TAC_EQ: return "sete";
    case TAC_NE: return "setne";
    case TAC_LT: return "setl";
    case TAC_LE: return "setle";
    case TAC_GT: return "setg";
    default:     return "setge";
    }
}

static void binary(Gen *g, const TacInstr *in)
{
    Operand r = in->r, a = in->a, b = in->b;

    if (a.cls == TC_FLOAT) {
        const char *simple = in->op == TAC_ADD ? "addsd" : in->op == TAC_SUB ? "subsd" :
                             in->op == TAC_MUL ? "mulsd" : NULL;
        if (simple) {
            float_to_xmm(g, a, "%xmm0");
            INS("%s %s, %%xmm0", simple, arg(g, b, 0));
            INS("movsd %%xmm0, %s", place(g, r, 0));
            return;
        }
        if (tac_is_compare(in->op)) {
            /* ucomisd: "above" is false when either side is NaN, as in Python */
            bool swap = in->op == TAC_LT || in->op == TAC_LE;
            forget(g);
            float_to_xmm(g, swap ? b : a, "%xmm0");
            INS("ucomisd %s, %%xmm0", arg(g, swap ? a : b, 0));
            switch (in->op) {
            case TAC_EQ: INS("sete %%al"); INS("setnp %%cl"); INS("andb %%cl, %%al"); break;
            case TAC_NE: INS("setne %%al"); INS("setp %%cl"); INS("orb %%cl, %%al"); break;
            case TAC_LT: case TAC_GT: INS("seta %%al"); break;
            default:     INS("setae %%al"); break;
            }
            INS("movzbl %%al, %%eax");
            result_in_eax(g, r);
            return;
        }
        const char *name = in->op == TAC_DIV ? "krait_float_div" :
                           in->op == TAC_FLOORDIV ? "krait_float_floordiv" :
                           in->op == TAC_MOD ? "krait_float_mod" : "krait_float_pow";
        helper_call(g, name, r, a, b);
        return;
    }

    switch (in->op) {
    case TAC_FLOORDIV: helper_call(g, "krait_int_floordiv", r, a, b); return;
    case TAC_MOD:      helper_call(g, "krait_int_mod", r, a, b); return;
    case TAC_POW:      helper_call(g, "krait_int_pow", r, a, b); return;
    default:           break;
    }

    sync(g, b);
    load_eax_to_change(g, a);
    const char *b_text = in_eax(g, b) ? "%eax" : arg(g, b, 0);
    switch (in->op) {
    case TAC_ADD: INS("addl %s, %%eax", b_text); break;
    case TAC_SUB: INS("subl %s, %%eax", b_text); break;
    case TAC_MUL: INS("imull %s, %%eax", b_text); break;
    default:
        INS("cmpl %s, %%eax", b_text);
        INS("%s %%al", int_set(in->op));
        INS("movzbl %%al, %%eax");
        break;
    }
    result_in_eax(g, r);
}

static void unary(Gen *g, const TacInstr *in)
{
    Operand r = in->r, a = in->a;

    switch (in->op) {
    case TAC_NEG:
        if (a.cls == TC_FLOAT) {
            INS("fldl %s", arg(g, a, 0));
            INS("fchs");
            INS("fstpl %s", place(g, r, 0));
        } else {
            load_eax_to_change(g, a);
            INS("negl %%eax");
            result_in_eax(g, r);
        }
        break;
    case TAC_NOT:
        load_eax_to_change(g, a);
        INS("xorl $1, %%eax");
        result_in_eax(g, r);
        break;
    case TAC_I2F:
        load_eax(g, a);
        INS("cvtsi2sd %%eax, %%xmm0");
        INS("movsd %%xmm0, %s", place(g, r, 0));
        break;
    default:    /* TAC_F2I: toward zero */
        forget(g);
        INS("cvttsd2si %s, %%eax", arg(g, a, 0));
        result_in_eax(g, r);
        break;
    }
}

static void copy(Gen *g, const TacInstr *in)
{
    if (in->r.cls == TC_FLOAT) {
        float_to_xmm(g, in->a, "%xmm0");
        INS("movsd %%xmm0, %s", place(g, in->r, 0));
        written_elsewhere(g, in->r);
        return;
    }
    if (!is_slot(in->a) && !(in->r.kind == OPD_TEMP && g->block_local[in->r.temp])) {
        INS("movl %s, %s", arg(g, in->a, 0), place(g, in->r, 0));   /* x = constant */
        written_elsewhere(g, in->r);
        return;
    }
    load_eax_to_change(g, in->a);
    result_in_eax(g, in->r);
}

static void address_to_ecx(Gen *g, Operand a)
{
    if (in_eax(g, a))
        INS("movl %%eax, %%ecx");
    else
        INS("movl %s, %%ecx", arg(g, a, 0));
}

static void load(Gen *g, const TacInstr *in)
{
    address_to_ecx(g, in->a);
    if (in->r.cls == TC_FLOAT) {
        INS("movsd %d(%%ecx), %%xmm0", in->offset);
        INS("movsd %%xmm0, %s", place(g, in->r, 0));
        written_elsewhere(g, in->r);
        return;
    }
    forget(g);
    INS("movl %d(%%ecx), %%eax", in->offset);
    result_in_eax(g, in->r);
}

static void store(Gen *g, const TacInstr *in)
{
    Operand b = in->b;

    address_to_ecx(g, in->a);
    if (b.cls == TC_FLOAT) {
        float_to_xmm(g, b, "%xmm0");
        INS("movsd %%xmm0, %d(%%ecx)", in->offset);
    } else if (is_slot(b)) {
        load_eax(g, b);
        INS("movl %%eax, %d(%%ecx)", in->offset);
    } else {
        INS("movl %s, %d(%%ecx)", arg(g, b, 0), in->offset);
    }
}

/* Set the flags for "a is not 0". */
static void test(Gen *g, Operand a)
{
    if (!is_slot(a))
        load_eax(g, a);
    if (in_eax(g, a) || !is_slot(a))
        INS("testl %%eax, %%eax");
    else
        INS("cmpl $0, %s", arg(g, a, 0));
}

static void check(Gen *g, Operand a)
{
    int ok = ++g->local_labels;

    test(g, a);
    INS("jne .LK%d", ok);
    INS("call " C_NAME "krait_none_error");
    emit(g, ".LK%d:\n", ok);
}

static TacClass returns(const TacInstr *in)
{
    if (in->runtime)
        return strcmp(in->runtime, "krait_float_from_str") == 0 ? TC_FLOAT : TC_INT;
    return in->func->type->kind == TY_NONE ? TC_INT : tac_class(in->func->type);
}

/* params: the PARAM instructions just before the CALL, in order. */
static void call(Gen *g, const TacInstr *in, TacInstr **params)
{
    int bytes = 0;

    for (int i = in->nargs - 1; i >= 0; i--) {
        push(g, params[i]->a);
        bytes += tac_class_size(params[i]->a.cls);
        if (params[i]->a.kind == OPD_TEMP)
            g->uses_left[params[i]->a.temp]--;
    }
    if (g->dirty && g->uses_left[g->cached.temp] == 0)
        g->dirty = false;
    forget(g);
    INS("call %s", callee_label(g, in));
    if (bytes)
        INS("addl $%d, %%esp", bytes);

    if (returns(in) == TC_FLOAT) {
        if (in->r.kind == OPD_NONE)
            INS("fstp %%st(0)");
        else
            INS("fstpl %s", place(g, in->r, 0));
    } else if (in->r.kind != OPD_NONE) {
        result_in_eax(g, in->r);
    }
}

static void ret(Gen *g, const TacInstr *in)
{
    if (in->a.kind != OPD_NONE) {
        if (in->a.cls == TC_FLOAT)
            INS("fldl %s", arg(g, in->a, 0));
        else
            load_eax(g, in->a);
    } else if (!g->func->def) {
        INS("xorl %%eax, %%eax");        /* the end of <main>: exit code 0 */
    }
    INS("leave");
    INS("ret");
    g->cached.kind = OPD_NONE;
    g->dirty = false;
}

/* "t = a < b" followed by "ifFalse t goto L", where nothing else reads t:
 * one compare and one conditional jump, without making t. */
static bool fuses(const Gen *g, const TacInstr *in, const TacInstr *next)
{
    return tac_is_compare(in->op) && in->a.cls != TC_FLOAT && next &&
           (next->op == TAC_IF || next->op == TAC_IF_FALSE) &&
           in->r.kind == OPD_TEMP && opd_equal(next->a, in->r) &&
           g->block_local[in->r.temp] && g->uses_left[in->r.temp] == 1;
}

static void compare_and_jump(Gen *g, const TacInstr *in, const TacInstr *next)
{
    static const char *const when[] = {"je", "jne", "jl", "jle", "jg", "jge"};
    static const char *const unless[] = {"jne", "je", "jge", "jg", "jle", "jl"};
    int k = in->op - TAC_EQ;

    sync(g, in->b);
    load_eax(g, in->a);
    INS("cmpl %s, %%eax", in_eax(g, in->b) ? "%eax" : arg(g, in->b, 0));
    spill(g);                       /* movl keeps the flags */
    INS("%s .L%d", next->op == TAC_IF ? when[k] : unless[k], next->label);
    g->cached.kind = OPD_NONE;
}

static void jump(Gen *g, const TacInstr *in)
{
    const char *jcc = "jmp";

    if (in->op != TAC_GOTO) {
        spill(g);
        test(g, in->a);
        jcc = in->op == TAC_IF ? "jne" : "je";
    } else {
        spill(g);
    }
    INS("%s .L%d", jcc, in->label);
    g->cached.kind = OPD_NONE;
}

/* ---- functions ------------------------------------------------------------ */

static bool ends_block(TacOp op)
{
    return op == TAC_GOTO || op == TAC_IF || op == TAC_IF_FALSE || op == TAC_RETURN;
}

/* Count reads of every temp, and find the temps that can stay in %eax. */
static void study(Gen *g, const TacFunc *f)
{
    int n = f->temp_count + 1;
    int *def_count = xalloc(n * sizeof(int));
    int *def_block = xalloc(n * sizeof(int));
    int *def_at = xalloc(n * sizeof(int));
    int block = 0;

    g->uses_left = xalloc(n * sizeof(int));
    g->block_local = xalloc(n * sizeof(bool));
    for (int t = 1; t < n; t++)
        g->block_local[t] = true;

    for (int i = 0; i < f->code->count; i++) {
        TacInstr *in = f->code->items[i];
        Operand *uses[2];
        if (in->op == TAC_LABEL)
            block++;
        int count = tac_uses(in, uses);
        for (int k = 0; k < count; k++) {
            if (uses[k]->kind != OPD_TEMP)
                continue;
            int t = uses[k]->temp;
            g->uses_left[t]++;
            if (def_count[t] == 0 || def_block[t] != block || def_at[t] >= i)
                g->block_local[t] = false;
        }
        Operand *def = tac_def(in);
        if (def && def->kind == OPD_TEMP) {
            int t = def->temp;
            if (++def_count[t] > 1)
                g->block_local[t] = false;
            def_block[t] = block;
            def_at[t] = i;
        }
        if (ends_block(in->op))
            block++;
    }
    for (int t = 1; t < n; t++)
        if (f->temp_class[t] == TC_FLOAT)
            g->block_local[t] = false;
}

static void function(Gen *g, const TacFunc *f)
{
    int frame = 0;

    g->func = f;
    g->local_bytes = f->def ? f->def->scope->var_bytes : 0;
    frame = g->local_bytes;
    g->temp_offset = xalloc((f->temp_count + 1) * sizeof(int));
    for (int t = 1; t <= f->temp_count; t++) {
        frame += tac_class_size(f->temp_class[t]);
        g->temp_offset[t] = -frame;
    }
    frame = (frame + 15) & ~15;
    study(g, f);
    g->cached.kind = OPD_NONE;
    g->dirty = false;

    const char *label = func_label(f->name);
    emit(g, "\n# %s\n", f->name);
    if (!f->def)
        emit(g, "    .globl %s\n", label);
    emit(g, "%s:\n", label);
    INS("pushl %%ebp");
    INS("movl %%esp, %%ebp");
    if (frame)
        INS("subl $%d, %%esp", frame);
#ifdef _WIN32
    if (!f->def)
        INS("call ___main");            /* MinGW's start-up code, as gcc calls it */
#endif
    for (int off = 0; off < g->local_bytes; off += 4)
        INS("movl $0, %d(%%ebp)", off - g->local_bytes);

    TacInstr **params = xalloc((f->code->count + 1) * sizeof *params);
    int nparams = 0;

    for (int i = 0; i < f->code->count; i++) {
        TacInstr *in = f->code->items[i];
        Operand *uses[2];

        if (in->op == TAC_LABEL) {
            forget(g);
            emit(g, ".L%d:\n", in->label);
            continue;
        }
        if (in->op == TAC_PARAM) {
            params[nparams++] = in;
            continue;               /* pushed by the CALL */
        }
        /* reads of this instruction are done: spill() only keeps values read later */
        int count = tac_uses(in, uses);
        for (int k = 0; k < count; k++)
            if (uses[k]->kind == OPD_TEMP)
                g->uses_left[uses[k]->temp]--;

        TacInstr *next = i + 1 < f->code->count ? f->code->items[i + 1] : NULL;
        if (fuses(g, in, next)) {
            compare_and_jump(g, in, next);
            g->uses_left[in->r.temp]--;
            i++;                    /* the jump is done */
            continue;
        }

        switch (in->op) {
        case TAC_GOTO: case TAC_IF: case TAC_IF_FALSE: jump(g, in); break;
        case TAC_COPY:   copy(g, in); break;
        case TAC_NEG: case TAC_NOT: case TAC_I2F: case TAC_F2I: unary(g, in); break;
        case TAC_LOAD:   load(g, in); break;
        case TAC_STORE:  store(g, in); break;
        case TAC_CHECK:  check(g, in->a); break;
        case TAC_CALL:
            call(g, in, params + nparams - in->nargs);
            nparams -= in->nargs;
            break;
        case TAC_RETURN: ret(g, in); break;
        default:         binary(g, in); break;
        }

        if (g->dirty && g->uses_left[g->cached.temp] == 0)
            g->dirty = false;       /* nothing reads it any more */
    }
}

/* ---- the program ---------------------------------------------------------- */

static void string_constant(Gen *g, int index, const char *text)
{
    emit(g, ".LS%d:\n    .ascii \"", index);
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p == '"' || *p == '\\')
            emit(g, "\\%c", *p);
        else if (*p >= 32 && *p < 127)
            emit(g, "%c", *p);
        else
            emit(g, "\\%03o", *p);
    }
    emit(g, "\\0\"\n");
}

char *x86_generate(const TacProgram *tac)
{
    Gen gen = {0}, *g = &gen;
    StrBuf out = {0};
    int global_bytes = tac->program->globals->var_bytes;

    g->out = &out;
    g->tac = tac;
    g->strings = list_new();
    g->floats = list_new();

    emit(g, "# Generated by krait: 32-bit x86, AT&T syntax\n");
    emit(g, "    .text\n");
    for (int i = 0; i < tac->funcs->count; i++)
        function(g, tac->funcs->items[i]);

    emit(g, "\n# global variables, all zero at the start\n");
    emit(g, "    .lcomm krait_globals, %d\n", global_bytes > 0 ? global_bytes : 4);

    if (g->strings->count || g->floats->count) {
        emit(g, "\n# constants\n");
#ifdef _WIN32
        emit(g, "    .section .rdata,\"dr\"\n");
#else
        emit(g, "    .section .rodata\n");
#endif
    }
    for (int i = 0; i < g->strings->count; i++)
        string_constant(g, i, g->strings->items[i]);
    if (g->floats->count)
        emit(g, "    .align 8\n");
    for (int i = 0; i < g->floats->count; i++) {
        double value = *(double *)g->floats->items[i];
        unsigned bits[2];
        memcpy(bits, &value, sizeof bits);
        emit(g, ".LF%d:\n    .long %u, %u            # %.17g\n", i, bits[0], bits[1], value);
    }
    return (char *)sb_str(&out);
}
