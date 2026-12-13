/* Three-address code: operands, instructions and printing (--tac). */
#include "tac.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "types.h"

/* ---- operands ------------------------------------------------------------ */

TacClass tac_class(const Type *type)
{
    switch (type->kind) {
    case TY_BOOL:
    case TY_INT:   return TC_INT;
    case TY_FLOAT: return TC_FLOAT;
    default:       return TC_REF;
    }
}

int tac_class_size(TacClass cls)
{
    return cls == TC_FLOAT ? 8 : 4;
}

Operand opd_temp(TacFunc *f, TacClass cls)
{
    Operand o = {.kind = OPD_TEMP, .cls = cls};

    if (f->temp_count + 1 >= f->temp_cap) {
        f->temp_cap = f->temp_cap ? 2 * f->temp_cap : 16;
        f->temp_class = realloc(f->temp_class, f->temp_cap * sizeof(TacClass));
        if (!f->temp_class) {
            fprintf(stderr, "krait: out of memory\n");
            exit(2);
        }
    }
    o.temp = ++f->temp_count;
    f->temp_class[o.temp] = cls;
    return o;
}

Operand opd_var(Symbol *sym)
{
    return (Operand){.kind = OPD_VAR, .cls = tac_class(sym->type), .var = sym};
}

Operand opd_int(long long value)
{
    return (Operand){.kind = OPD_INT, .cls = TC_INT, .int_val = value};
}

Operand opd_float(double value)
{
    return (Operand){.kind = OPD_FLOAT, .cls = TC_FLOAT, .float_val = value};
}

Operand opd_str(const char *text)
{
    return (Operand){.kind = OPD_STR, .cls = TC_REF, .str_val = text};
}

Operand opd_null(void)
{
    return (Operand){.kind = OPD_NULL, .cls = TC_REF};
}

bool opd_equal(Operand a, Operand b)
{
    if (a.kind != b.kind)
        return false;
    switch (a.kind) {
    case OPD_NONE:
    case OPD_NULL:  return true;
    case OPD_TEMP:  return a.temp == b.temp;
    case OPD_VAR:   return a.var == b.var;
    case OPD_INT:   return a.int_val == b.int_val;
    case OPD_FLOAT: return memcmp(&a.float_val, &b.float_val, sizeof(double)) == 0;
    case OPD_STR:   return strcmp(a.str_val, b.str_val) == 0;
    }
    return false;
}

bool opd_is_const(Operand a)
{
    return a.kind == OPD_INT || a.kind == OPD_FLOAT || a.kind == OPD_STR || a.kind == OPD_NULL;
}

/* ---- instructions -------------------------------------------------------- */

TacInstr *tac_instr(TacOp op)
{
    TacInstr *in = xalloc(sizeof(TacInstr));
    in->op = op;
    return in;
}

const char *tac_op_text(TacOp op)
{
    switch (op) {
    case TAC_ADD:      return "+";
    case TAC_SUB:      return "-";
    case TAC_MUL:      return "*";
    case TAC_DIV:      return "/";
    case TAC_FLOORDIV: return "//";
    case TAC_MOD:      return "%";
    case TAC_POW:      return "**";
    case TAC_EQ:       return "==";
    case TAC_NE:       return "!=";
    case TAC_LT:       return "<";
    case TAC_LE:       return "<=";
    case TAC_GT:       return ">";
    case TAC_GE:       return ">=";
    default:           return "?";
    }
}

bool tac_is_compare(TacOp op)
{
    return op >= TAC_EQ && op <= TAC_GE;
}

bool tac_is_binary(TacOp op)
{
    return (op >= TAC_ADD && op <= TAC_POW) || tac_is_compare(op);
}

Operand *tac_def(TacInstr *in)
{
    switch (in->op) {
    case TAC_LABEL: case TAC_GOTO: case TAC_IF: case TAC_IF_FALSE:
    case TAC_STORE: case TAC_CHECK: case TAC_PARAM: case TAC_RETURN:
        return NULL;
    default:
        return in->r.kind == OPD_NONE ? NULL : &in->r;
    }
}

int tac_uses(TacInstr *in, Operand **uses)
{
    int n = 0;

    if (in->op == TAC_LABEL || in->op == TAC_GOTO)
        return 0;
    if (in->a.kind != OPD_NONE)
        uses[n++] = &in->a;
    if (in->b.kind != OPD_NONE)
        uses[n++] = &in->b;
    return n;
}

bool tac_has_effect(const TacInstr *in)
{
    switch (in->op) {
    case TAC_DIV:
    case TAC_FLOORDIV:
    case TAC_MOD:                   /* can stop with "division by zero" */
        return !(in->b.kind == OPD_INT && in->b.int_val != 0) &&
               !(in->b.kind == OPD_FLOAT && in->b.float_val != 0);
    case TAC_COPY: case TAC_ADD: case TAC_SUB: case TAC_MUL: case TAC_POW:
    case TAC_NEG: case TAC_NOT:
    case TAC_EQ: case TAC_NE: case TAC_LT: case TAC_LE: case TAC_GT: case TAC_GE:
    case TAC_I2F: case TAC_F2I: case TAC_LOAD:
        return false;
    default:
        return true;
    }
}

/* ---- printing ------------------------------------------------------------ */

/* The shortest text that reads back as the same number, as Python prints it. */
static char *float_text(double value)
{
    char *text = NULL;

    for (int digits = 1; digits <= 17; digits++) {
        text = format("%.*g", digits, value);
        if (strtod(text, NULL) == value)
            break;
    }
    return strpbrk(text, ".einf") ? text : format("%s.0", text);
}

static char *opd_text(Operand o)
{
    switch (o.kind) {
    case OPD_NONE:  return "";
    case OPD_TEMP:  return format("t%d", o.temp);
    case OPD_VAR:   return format("%s", o.var->name);
    case OPD_INT:   return format("%lld", o.int_val);
    case OPD_FLOAT: return float_text(o.float_val);
    case OPD_STR:   return quoted(o.str_val);
    case OPD_NULL:  return "None";
    }
    return "?";
}

static char *instr_text(const TacInstr *in)
{
    const char *r = opd_text(in->r), *a = opd_text(in->a), *b = opd_text(in->b);

    switch (in->op) {
    case TAC_LABEL:    return format("L%d:", in->label);
    case TAC_GOTO:     return format("goto L%d", in->label);
    case TAC_IF:       return format("if %s goto L%d", a, in->label);
    case TAC_IF_FALSE: return format("ifFalse %s goto L%d", a, in->label);
    case TAC_COPY:     return format("%s = %s", r, a);
    case TAC_NEG:      return format("%s = -%s", r, a);
    case TAC_NOT:      return format("%s = not %s", r, a);
    case TAC_I2F:      return format("%s = (float) %s", r, a);
    case TAC_F2I:      return format("%s = (int) %s", r, a);
    case TAC_LOAD:     return format("%s = *(%s + %d)", r, a, in->offset);
    case TAC_STORE:    return format("*(%s + %d) = %s", a, in->offset, b);
    case TAC_CHECK:    return format("check %s", a);
    case TAC_PARAM:    return format("param %s", a);
    case TAC_RETURN:   return in->a.kind == OPD_NONE ? "return" : format("return %s", a);
    case TAC_CALL: {
        const char *name = in->func ? in->func->owner
                                      ? format("%s.%s", in->func->owner->name, in->func->name)
                                      : in->func->name
                                    : in->runtime;
        return in->r.kind == OPD_NONE ? format("call %s, %d", name, in->nargs)
                                      : format("%s = call %s, %d", r, name, in->nargs);
    }
    default:
        return format("%s = %s %s %s", r, a, tac_op_text(in->op), b);
    }
}

static void print_storage(const char *kind, const Symbol *sym)
{
    printf("%s %s: %s  (offset %d, %d bytes)\n", kind, sym->name, type_text(sym->type),
           sym->offset, sym->size);
}

static void print_func(const TacFunc *f)
{
    const FuncDef *def = f->def;

    if (def) {
        printf("function %s(", f->name);
        for (int i = 0; i < def->params->count; i++) {
            const Param *p = def->params->items[i];
            printf("%s%s: %s", i ? ", " : "", p->name, type_text(p->sym->type));
        }
        printf(")");
        if (def->type->kind != TY_NONE)
            printf(" -> %s", type_text(def->type));
        printf("\n");
        for (int i = 0; i < def->scope->symbols->count; i++) {
            const Symbol *sym = def->scope->symbols->items[i];
            if (sym->kind == SYM_LOCAL) {
                printf("    ");
                print_storage("local", sym);
            }
        }
    } else {
        printf("function %s()\n", f->name);
    }

    for (int i = 0; i < f->code->count; i++) {
        const TacInstr *in = f->code->items[i];
        char *text = instr_text(in);

        if (in->op == TAC_LABEL)
            printf("%s", text);
        else
            printf("    %s", text);
        if (in->note)
            printf("%*s# %s", (int)(strlen(text) < 28 ? 28 - strlen(text) : 1), "", in->note);
        printf("\n");
    }
}

void tac_print(const TacProgram *tac)
{
    const Scope *globals = tac->program->globals;
    bool any = false;

    for (int i = 0; i < globals->symbols->count; i++) {
        const Symbol *sym = globals->symbols->items[i];
        if (sym->kind == SYM_GLOBAL) {
            print_storage("global", sym);
            any = true;
        }
    }
    for (int i = 0; i < tac->funcs->count; i++) {
        if (any || i > 0)
            printf("\n");
        print_func(tac->funcs->items[i]);
    }
}

int tac_count(const TacProgram *tac)
{
    int n = 0;

    for (int i = 0; i < tac->funcs->count; i++) {
        const TacFunc *f = tac->funcs->items[i];
        for (int j = 0; j < f->code->count; j++)
            n += ((const TacInstr *)f->code->items[j])->op != TAC_LABEL;
    }
    return n;
}
