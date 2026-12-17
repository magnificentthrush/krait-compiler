/* ABSTRACT SYNTAX TREE: the functions the parser's actions call to build
 * nodes, and the printer behind --ast and --typed-ast. */
#include "types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- construction -------------------------------------------------------- */

/* A new, zeroed expression node of the given kind at a source position. */
Expr *expr_new(ExprKind kind, Loc loc)
{
    Expr *e = xalloc(sizeof(Expr));
    e->kind = kind;
    e->loc = loc;
    return e;
}

/* A node with two children: arithmetic (a + b), comparison (a < b) or
 * logical (a and b). The parser's precedence decides what left and right are. */
Expr *expr_binary(ExprKind kind, Op op, Loc loc, Expr *left, Expr *right)
{
    Expr *e = expr_new(kind, loc);
    e->binary.op = op;
    e->binary.left = left;
    e->binary.right = right;
    return e;
}

/* A node with one child: -a, +a or not a. */
Expr *expr_unary(Op op, Loc loc, Expr *operand)
{
    Expr *e = expr_new(EX_UNARY, loc);
    e->unary.op = op;
    e->unary.operand = operand;
    return e;
}

/* A new, zeroed statement node. */
Stmt *stmt_new(StmtKind kind, Loc loc)
{
    Stmt *s = xalloc(sizeof(Stmt));
    s->kind = kind;
    s->loc = loc;
    return s;
}

/* A type as written in the source, for example list[int] (elem is int). */
TypeName *type_name_new(const char *name, TypeName *elem, Loc loc)
{
    TypeName *t = xalloc(sizeof(TypeName));
    t->name = name;
    t->elem = elem;
    t->loc = loc;
    return t;
}

/* How an operator is written in Python, for tree printing and error messages. */
const char *op_text(Op op)
{
    switch (op) {
    case OP_ADD: return "+";
    case OP_SUB: return "-";
    case OP_MUL: return "*";
    case OP_DIV: return "/";
    case OP_FLOORDIV: return "//";
    case OP_MOD: return "%";
    case OP_POW: return "**";
    case OP_NEG: return "-";
    case OP_POS: return "+";
    case OP_NOT: return "not";
    case OP_EQ: return "==";
    case OP_NE: return "!=";
    case OP_LT: return "<";
    case OP_LE: return "<=";
    case OP_GT: return ">";
    case OP_GE: return ">=";
    case OP_IS: return "is";
    case OP_IS_NOT: return "is not";
    case OP_AND: return "and";
    case OP_OR: return "or";
    }
    return "?";
}

/* ---- printing ------------------------------------------------------------ */

/* The tree is first turned into labelled nodes. Drawing the branches is then
 * one small function that does not care what the nodes mean. */
typedef struct Node {
    char *label;
    List *kids;
} Node;

static Node *node(char *label)
{
    Node *n = xalloc(sizeof(Node));
    n->label = label;
    n->kids = list_new();
    return n;
}

/* Print the children of n with |-- and `-- branches, one per line. */
static void draw(const Node *n, const char *indent)
{
    for (int i = 0; i < n->kids->count; i++) {
        const Node *kid = n->kids->items[i];
        bool last = i == n->kids->count - 1;
        printf("%s%s%s\n", indent, last ? "`-- " : "|-- ", kid->label);
        draw(kid, format("%s%s", indent, last ? "    " : "|   "));
    }
}

static Node *stmt_node(const Stmt *s);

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

/* A written type back as text: list[int]. */
static char *type_name_text(const TypeName *t)
{
    return t->elem ? format("%s[%s]", t->name, type_name_text(t->elem))
                   : format("%s", t->name);
}

static Node *expr_node(const Expr *e);

/* A label node with one expression under it, for example Start / Stop / Step. */
static Node *labelled(const char *label, const Expr *e)
{
    Node *n = node(format("%s", label));
    list_add(n->kids, expr_node(e));
    return n;
}

/* Label of a call node. After semantic analysis it says what was called. */
static char *call_label(const Expr *e)
{
    static const char *const builtins[] = {
        [BI_PRINT] = "print", [BI_INPUT] = "input", [BI_LEN] = "len", [BI_ABS] = "abs",
        [BI_MIN] = "min", [BI_MAX] = "max", [BI_APPEND] = "append", [BI_POP] = "pop",
    };

    switch (e->call.kind) {
    case CALL_FUNCTION:    return format("Call %s", e->call.func->name);
    case CALL_METHOD:      return format("Call %s.%s", e->call.func->owner->name,
                                         e->call.func->name);
    case CALL_CONSTRUCTOR: return format("New %s", e->call.cls->name);
    case CALL_BUILTIN:     return format("Call built-in %s", builtins[e->call.builtin]);
    default:               return format("Call");
    }
}

/* Turn an expression into a labelled node with its children. After type
 * checking, the type is added to the label ("Binary + : int"). */
static Node *expr_node(const Expr *e)
{
    Node *n = node(NULL);
    char *label = NULL;

    switch (e->kind) {
    case EX_INT:   label = format("Int %lld", e->int_val); break;
    case EX_FLOAT: label = format("Float %s", float_text(e->float_val)); break;
    case EX_BOOL:  label = format("Bool %s", e->bool_val ? "True" : "False"); break;
    case EX_STR:   label = format("Str %s", quoted(e->str_val)); break;
    case EX_NONE:  label = format("None"); break;
    case EX_NAME:  label = format("Name %s", e->name.name); break;
    case EX_LIST:
        label = format("List");
        for (int i = 0; i < e->list.elems->count; i++)
            list_add(n->kids, expr_node(e->list.elems->items[i]));
        break;
    case EX_UNARY:
        label = format("Unary %s", op_text(e->unary.op));
        list_add(n->kids, expr_node(e->unary.operand));
        break;
    case EX_BINARY:
    case EX_COMPARE:
    case EX_LOGICAL:
        label = format("%s %s", e->kind == EX_BINARY ? "Binary"
                              : e->kind == EX_COMPARE ? "Compare" : "Logical",
                       op_text(e->binary.op));
        list_add(n->kids, expr_node(e->binary.left));
        list_add(n->kids, expr_node(e->binary.right));
        break;
    case EX_CALL:
        label = call_label(e);
        if (e->call.kind == CALL_UNRESOLVED)
            list_add(n->kids, expr_node(e->call.callee));
        if (e->call.self)
            list_add(n->kids, labelled("Object", e->call.self));
        for (int i = 0; i < e->call.args->count; i++)
            list_add(n->kids, expr_node(e->call.args->items[i]));
        for (int i = 0; i < e->call.keywords->count; i++) {
            const Keyword *k = e->call.keywords->items[i];
            list_add(n->kids, labelled(format("Keyword %s", k->name), k->value));
        }
        break;
    case EX_ATTR:
        label = format("Attribute .%s", e->attr.name);
        list_add(n->kids, expr_node(e->attr.object));
        break;
    case EX_INDEX:
        label = format("Index");
        list_add(n->kids, expr_node(e->index.object));
        list_add(n->kids, expr_node(e->index.index));
        break;
    case EX_CAST:
        label = format("Cast");
        list_add(n->kids, expr_node(e->cast.operand));
        break;
    }
    if (e->type && e->type->kind != TY_NONE)
        label = format("%s : %s", label, type_text(e->type));
    n->label = label;
    return n;
}

/* A label with one child per statement: Then, Else, Body, Program. */
static Node *block_node(const char *label, const List *stmts)
{
    Node *n = node(format("%s", label));
    for (int i = 0; i < stmts->count; i++)
        list_add(n->kids, stmt_node(stmts->items[i]));
    return n;
}

/* A function: its signature as the label and its body as children. */
static Node *func_node(const FuncDef *f)
{
    StrBuf sb = {0};

    sb_text(&sb, format("Function %s(", f->name));
    for (int i = 0; i < f->params->count; i++) {
        const Param *p = f->params->items[i];
        sb_text(&sb, i ? ", " : "");
        sb_text(&sb, p->name);
        if (p->annotation)
            sb_text(&sb, format(": %s", type_name_text(p->annotation)));
    }
    sb_text(&sb, ")");
    if (f->returns)
        sb_text(&sb, format(" -> %s", type_name_text(f->returns)));
    return block_node(sb_str(&sb), f->body);
}

/* Turn a statement into a labelled node with its children. */
static Node *stmt_node(const Stmt *s)
{
    Node *n = node(NULL);

    switch (s->kind) {
    case ST_EXPR:
        n->label = "Expression";
        list_add(n->kids, expr_node(s->expr));
        break;
    case ST_ASSIGN:
        n->label = s->assign.annotation
                 ? format("Assign : %s", type_name_text(s->assign.annotation)) : "Assign";
        list_add(n->kids, expr_node(s->assign.target));
        if (s->assign.value)
            list_add(n->kids, expr_node(s->assign.value));
        break;
    case ST_UPDATE:
        n->label = format("Update %s=", op_text(s->update.op));
        list_add(n->kids, expr_node(s->update.target));
        list_add(n->kids, expr_node(s->update.value));
        break;
    case ST_IF:
        n->label = "If";
        list_add(n->kids, expr_node(s->if_.cond));
        list_add(n->kids, block_node("Then", s->if_.then));
        if (s->if_.otherwise)
            list_add(n->kids, block_node("Else", s->if_.otherwise));
        break;
    case ST_WHILE:
        n->label = "While";
        list_add(n->kids, expr_node(s->while_.cond));
        list_add(n->kids, block_node("Body", s->while_.body));
        break;
    case ST_FOR:
        n->label = s->for_.is_range ? "For range" : "For";
        list_add(n->kids, expr_node(s->for_.target));
        if (s->for_.is_range) {
            list_add(n->kids, labelled("Start", s->for_.start));
            list_add(n->kids, labelled("Stop", s->for_.stop));
            list_add(n->kids, labelled("Step", s->for_.step));
        } else {
            list_add(n->kids, expr_node(s->for_.iterable));
        }
        list_add(n->kids, block_node("Body", s->for_.body));
        break;
    case ST_BREAK:    n->label = "Break"; break;
    case ST_CONTINUE: n->label = "Continue"; break;
    case ST_PASS:     n->label = "Pass"; break;
    case ST_RETURN:
        n->label = "Return";
        if (s->expr)
            list_add(n->kids, expr_node(s->expr));
        break;
    case ST_GLOBAL: {
        StrBuf sb = {0};
        sb_text(&sb, "Global");
        for (int i = 0; i < s->global.names->count; i++)
            sb_text(&sb, format("%s %s", i ? "," : "", (char *)s->global.names->items[i]));
        n->label = sb.data;
        break;
    }
    case ST_IMPORT:
        n->label = s->import.name
                 ? format("Import %s from %s", s->import.name, s->import.module)
                 : format("Import %s", s->import.module);
        break;
    case ST_FUNC:
        return func_node(s->func);
    case ST_CLASS:
        return block_node(format("%s %s", s->cls->is_struct ? "Struct" : "Class",
                                 s->cls->name), s->cls->body);
    }
    return n;
}

/* --ast / --typed-ast: print the whole program as a tree. */
void ast_print(const Program *program)
{
    Node *root = block_node("Program", program->body);
    printf("%s\n", root->label);
    draw(root, "");
}
