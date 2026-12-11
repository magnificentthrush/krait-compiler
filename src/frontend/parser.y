/* Token definitions. The grammar is added with the parser (issue #3). */

%code requires {
#include "ast.h"
}

%code {
#include "diag.h"
#include "lexer.h"
static void yyerror(const char *message);
}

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

%%

program: %empty ;

%%

static void yyerror(const char *message)
{
    diag_error(yylloc, "%s", message);
}
