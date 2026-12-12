/* Syntax analyzer.
 *
 * Operator precedence comes from one rule per level (or_expr, and_expr, ...),
 * so the grammar has no conflicts and needs no precedence declarations.
 */

%code requires {
#include "ast.h"
}

%code {
#include <string.h>
#include "diag.h"
#include "lexer.h"

static void yyerror(const char *message);
static List *stmts_add(List *stmts, Stmt *stmt);
static Stmt *assignment(Loc loc, Expr *target, TypeName *annotation, Expr *value);
static void check_target(Expr *target);

static Program *result;
}

%define parse.error detailed
%define parse.lac full
%expect 0

%locations
%define api.location.type {Loc}
%code {
#define YYLLOC_DEFAULT(cur, rhs, n) ((cur) = YYRHSLOC(rhs, (n) ? 1 : 0))
}

%union {
    long long ival;
    double fval;
    const char *str;
    Op op;
    bool flag;
    Expr *expr;
    Stmt *stmt;
    List *list;
    TypeName *type;
    Param *param;
    struct { List *args, *keywords; } args;
}

%token END 0      "end of file"
%token NEWLINE    "end of line"
%token INDENT     "indent"
%token DEDENT     "unindent"
%token <str>  NAME "name"
%token <ival> INT  "integer"
%token <fval> FLOAT "number"
%token <str>  STRING "string"
%token <op>   AUGASSIGN "update operator"

%token AND "and" BREAK "break" CLASS "class" CONTINUE "continue" DEF "def"
%token ELIF "elif" ELSE "else" FALSE "False" FOR "for" FROM "from"
%token GLOBAL "global" IF "if" IMPORT "import" IN "in" IS "is" NONE "None"
%token NOT "not" OR "or" PASS "pass" RETURN "return" TRUE "True" WHILE "while"
%token ARROW "->" EQ "==" NE "!=" LE "<=" GE ">=" POW "**" FLOORDIV "//"

/* After "error NEWLINE", an INDENT belongs to the broken line. */
%precedence END_OF_ERROR
%precedence INDENT

%type <list>  stmts block else_part names params param_list exprs expr_list
%type <stmt>  stmt simple_stmt compound_stmt func_def class_def
%type <param> param
%type <type>  type returns
%type <flag>  decorator
%type <expr>  expr or_expr and_expr not_expr comparison chain sum term factor
%type <expr>  power postfix atom
%type <str>   string
%type <op>    comp_op
%type <args>  args arg_list

%%

/* ---- program and blocks -------------------------------------------------- */

program
    : %empty                        { result->body = list_new(); }
    | stmts                         { result->body = $1; }
    ;

stmts
    : stmt                          { $$ = stmts_add(list_new(), $1); }
    | stmts stmt                    { $$ = stmts_add($1, $2); }
    ;

stmt
    : simple_stmt NEWLINE           { $$ = $1; }
    | compound_stmt                 { $$ = $1; }
      /* After an error, skip to the end of the line. If that line opened a
         block, still parse the block, and any else that belongs to it, so
         that only real errors are reported. yyerrok turns error messages back
         on at once; Bison would otherwise hide an error on the next line. */
    | error NEWLINE         %prec END_OF_ERROR { $$ = NULL; yyerrok; }
    | error NEWLINE INDENT { yyerrok; } stmts DEDENT else_part { $$ = NULL; }
    | INDENT stmts DEDENT
        {
            diag_error(@1, "syntax error, unexpected indent");
            $$ = NULL;
        }
    ;

block
    : simple_stmt NEWLINE           { $$ = stmts_add(list_new(), $1); }
    | NEWLINE INDENT stmts DEDENT   { $$ = $3; }
    ;

/* ---- simple statements --------------------------------------------------- */

simple_stmt
    : expr                          { $$ = stmt_new(ST_EXPR, @1); $$->expr = $1; }
    | expr '=' expr                 { $$ = assignment(@1, $1, NULL, $3); }
    | expr ':' type                 { $$ = assignment(@1, $1, $3, NULL); }
    | expr ':' type '=' expr        { $$ = assignment(@1, $1, $3, $5); }
    | expr AUGASSIGN expr
        {
            check_target($1);
            $$ = stmt_new(ST_UPDATE, @1);
            $$->update.target = $1;
            $$->update.op = $2;
            $$->update.value = $3;
        }
    | RETURN                        { $$ = stmt_new(ST_RETURN, @1); }
    | RETURN expr                   { $$ = stmt_new(ST_RETURN, @1); $$->expr = $2; }
    | BREAK                         { $$ = stmt_new(ST_BREAK, @1); }
    | CONTINUE                      { $$ = stmt_new(ST_CONTINUE, @1); }
    | PASS                          { $$ = stmt_new(ST_PASS, @1); }
    | GLOBAL names                  { $$ = stmt_new(ST_GLOBAL, @1); $$->global.names = $2; }
    | IMPORT NAME                   { $$ = stmt_new(ST_IMPORT, @1); $$->import.module = $2; }
    | FROM NAME IMPORT NAME
        {
            $$ = stmt_new(ST_IMPORT, @1);
            $$->import.module = $2;
            $$->import.name = $4;
        }
    ;

names
    : NAME                          { $$ = list_add(list_new(), (void *)$1); }
    | names ',' NAME                { $$ = list_add($1, (void *)$3); }
    ;

/* ---- compound statements ------------------------------------------------- */

compound_stmt
    : IF expr ':' block else_part
        {
            $$ = stmt_new(ST_IF, @1);
            $$->if_.cond = $2;
            $$->if_.then = $4;
            $$->if_.otherwise = $5;
        }
    | WHILE expr ':' block
        {
            $$ = stmt_new(ST_WHILE, @1);
            $$->while_.cond = $2;
            $$->while_.body = $4;
        }
    | FOR NAME IN expr ':' block
        {
            $$ = stmt_new(ST_FOR, @1);
            $$->for_.target = expr_new(EX_NAME, @2);
            $$->for_.target->name.name = $2;
            $$->for_.iterable = $4;
            $$->for_.body = $6;
        }
    | func_def
    | class_def
    ;

/* elif is stored as an if inside the else block. */
else_part
    : %empty                        { $$ = NULL; }
    | ELSE ':' block                { $$ = $3; }
    | ELIF expr ':' block else_part
        {
            Stmt *s = stmt_new(ST_IF, @1);
            s->if_.cond = $2;
            s->if_.then = $4;
            s->if_.otherwise = $5;
            $$ = list_add(list_new(), s);
        }
    ;

func_def
    : DEF NAME '(' params ')' returns ':' block
        {
            $$ = stmt_new(ST_FUNC, @1);
            $$->func = xalloc(sizeof(FuncDef));
            $$->func->name = $2;
            $$->func->params = $4;
            $$->func->returns = $6;
            $$->func->body = $8;
            $$->func->loc = @2;
        }
    ;

params
    : %empty                        { $$ = list_new(); }
    | param_list
    | param_list ','
    ;

param_list
    : param                         { $$ = list_add(list_new(), $1); }
    | param_list ',' param          { $$ = list_add($1, $3); }
    ;

param
    : NAME
        {
            $$ = xalloc(sizeof(Param));
            $$->name = $1;
            $$->loc = @1;
        }
    | NAME ':' type
        {
            $$ = xalloc(sizeof(Param));
            $$->name = $1;
            $$->annotation = $3;
            $$->loc = @1;
        }
    ;

returns
    : %empty                        { $$ = NULL; }
    | ARROW type                    { $$ = $2; }
    ;

class_def
    : decorator CLASS NAME ':' block
        {
            $$ = stmt_new(ST_CLASS, @2);
            $$->cls = xalloc(sizeof(ClassDef));
            $$->cls->name = $3;
            $$->cls->is_struct = $1;
            $$->cls->body = $5;
            $$->cls->loc = @3;
        }
    ;

decorator
    : %empty                        { $$ = false; }
    | '@' NAME NEWLINE
        {
            $$ = strcmp($2, "dataclass") == 0;
            if (!$$)
                diag_error(@2, "the only supported decorator is @dataclass");
        }
    ;

type
    : NAME                          { $$ = type_name_new($1, NULL, @1); }
    | NAME '[' type ']'             { $$ = type_name_new($1, $3, @1); }
    | STRING                        { $$ = type_name_new($1, NULL, @1); }
    | NONE                          { $$ = type_name_new("None", NULL, @1); }
    ;

/* ---- expressions, loosest first ------------------------------------------ */

expr
    : or_expr
    ;

or_expr
    : and_expr
    | or_expr OR and_expr           { $$ = expr_binary(EX_LOGICAL, OP_OR, @2, $1, $3); }
    ;

and_expr
    : not_expr
    | and_expr AND not_expr         { $$ = expr_binary(EX_LOGICAL, OP_AND, @2, $1, $3); }
    ;

not_expr
    : comparison
    | NOT not_expr                  { $$ = expr_unary(OP_NOT, @1, $2); }
    ;

comparison
    : sum
    | chain
    ;

/* Python reads a < b < c as (a < b) and (b < c). Krait rejects it rather than
   giving it another meaning. */
chain
    : sum comp_op sum               { $$ = expr_binary(EX_COMPARE, $2, @2, $1, $3); }
    | chain comp_op sum
        {
            diag_error(@2, "chained comparisons are not supported, use 'and'");
            $$ = $1;
        }
    ;

comp_op
    : EQ                            { $$ = OP_EQ; }
    | NE                            { $$ = OP_NE; }
    | '<'                           { $$ = OP_LT; }
    | LE                            { $$ = OP_LE; }
    | '>'                           { $$ = OP_GT; }
    | GE                            { $$ = OP_GE; }
    | IS                            { $$ = OP_IS; }
    | IS NOT                        { $$ = OP_IS_NOT; }
    ;

sum
    : term
    | sum '+' term                  { $$ = expr_binary(EX_BINARY, OP_ADD, @2, $1, $3); }
    | sum '-' term                  { $$ = expr_binary(EX_BINARY, OP_SUB, @2, $1, $3); }
    ;

term
    : factor
    | term '*' factor               { $$ = expr_binary(EX_BINARY, OP_MUL, @2, $1, $3); }
    | term '/' factor               { $$ = expr_binary(EX_BINARY, OP_DIV, @2, $1, $3); }
    | term FLOORDIV factor          { $$ = expr_binary(EX_BINARY, OP_FLOORDIV, @2, $1, $3); }
    | term '%' factor               { $$ = expr_binary(EX_BINARY, OP_MOD, @2, $1, $3); }
    ;

factor
    : power
    | '-' factor                    { $$ = expr_unary(OP_NEG, @1, $2); }
    | '+' factor                    { $$ = expr_unary(OP_POS, @1, $2); }
    ;

/* -2 ** 2 is -(2 ** 2), and 2 ** 3 ** 2 is 2 ** (3 ** 2). */
power
    : postfix
    | postfix POW factor            { $$ = expr_binary(EX_BINARY, OP_POW, @2, $1, $3); }
    ;

postfix
    : atom
    | postfix '(' args ')'
        {
            $$ = expr_new(EX_CALL, @1);
            $$->call.callee = $1;
            $$->call.args = $3.args;
            $$->call.keywords = $3.keywords;
        }
    | postfix '[' expr ']'
        {
            $$ = expr_new(EX_INDEX, @1);
            $$->index.object = $1;
            $$->index.index = $3;
        }
    | postfix '.' NAME
        {
            $$ = expr_new(EX_ATTR, @3);
            $$->attr.object = $1;
            $$->attr.name = $3;
        }
    ;

args
    : %empty                        { $$.args = list_new(); $$.keywords = list_new(); }
    | arg_list
    | arg_list ','
    ;

arg_list
    : expr
        {
            $$.args = list_add(list_new(), $1);
            $$.keywords = list_new();
        }
    | NAME '=' expr
        {
            Keyword *k = xalloc(sizeof(Keyword));
            k->name = $1;
            k->value = $3;
            k->loc = @1;
            $$.args = list_new();
            $$.keywords = list_add(list_new(), k);
        }
    | arg_list ',' expr
        {
            if ($1.keywords->count > 0)
                diag_error(@3, "a plain argument cannot follow a keyword argument");
            $$ = $1;
            list_add($$.args, $3);
        }
    | arg_list ',' NAME '=' expr
        {
            Keyword *k = xalloc(sizeof(Keyword));
            k->name = $3;
            k->value = $5;
            k->loc = @3;
            $$ = $1;
            list_add($$.keywords, k);
        }
    ;

atom
    : NAME                          { $$ = expr_new(EX_NAME, @1); $$->name.name = $1; }
    | INT                           { $$ = expr_new(EX_INT, @1); $$->int_val = $1; }
    | FLOAT                         { $$ = expr_new(EX_FLOAT, @1); $$->float_val = $1; }
    | string                        { $$ = expr_new(EX_STR, @1); $$->str_val = $1; }
    | TRUE                          { $$ = expr_new(EX_BOOL, @1); $$->bool_val = true; }
    | FALSE                         { $$ = expr_new(EX_BOOL, @1); $$->bool_val = false; }
    | NONE                          { $$ = expr_new(EX_NONE, @1); }
    | '(' expr ')'                  { $$ = $2; }
    | '[' exprs ']'                 { $$ = expr_new(EX_LIST, @1); $$->list.elems = $2; }
    ;

string
    : STRING
    | string STRING                 { $$ = format("%s%s", $1, $2); }
    ;

exprs
    : %empty                        { $$ = list_new(); }
    | expr_list
    | expr_list ','
    ;

expr_list
    : expr                          { $$ = list_add(list_new(), $1); }
    | expr_list ',' expr            { $$ = list_add($1, $3); }
    ;

%%

/* One error per line is enough: the first one is the useful one. */
static void yyerror(const char *message)
{
    if (!diag_error_on_line(yylloc.line))
        diag_error(yylloc, "%s", message);
}

static List *stmts_add(List *stmts, Stmt *stmt)
{
    return stmt ? list_add(stmts, stmt) : stmts;
}

static void check_target(Expr *target)
{
    if (target->kind != EX_NAME && target->kind != EX_ATTR && target->kind != EX_INDEX)
        diag_error(target->loc, "only a name, a field or a list element can be assigned to");
}

static Stmt *assignment(Loc loc, Expr *target, TypeName *annotation, Expr *value)
{
    Stmt *s = stmt_new(ST_ASSIGN, loc);

    check_target(target);
    if (annotation && target->kind == EX_INDEX)
        diag_error(target->loc, "a list element cannot have a type annotation");
    s->assign.target = target;
    s->assign.annotation = annotation;
    s->assign.value = value;
    return s;
}

Program *parse(const char *source)
{
    result = xalloc(sizeof(Program));
    lexer_init(source);
    if (yyparse() != 0 || !result->body)
        result->body = list_new();
    return result;
}
