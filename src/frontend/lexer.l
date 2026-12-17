/* Lexical analyzer.
 *
 * Python marks blocks with indentation, so the scanner works in two layers:
 *
 *   scan()   the Flex scanner. At the start of each line it measures the
 *            indentation and compares it with a stack of open blocks.
 *   yylex()  what the parser calls. It hands out the DEDENT tokens that
 *            scan() owes, because one line can close several blocks, and adds
 *            the final NEWLINE and DEDENTs at the end of the file.
 */

/* noyywrap: one input only, so no yywrap() is needed (no -lfl when linking).
 * nounput/noinput: we never push characters back by hand, so drop those helpers.
 * never-interactive: the whole file is in memory, read it in big blocks. */
%option noyywrap nounput noinput never-interactive 8bit

/* BOL     start of a line, before its indentation is measured
 * TRIPLE  inside a triple-quoted string */
%x BOL TRIPLE

%{
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diag.h"
#include "lexer.h"
#include "ast.h"
#include "parser.tab.h"

/* Rename the Flex scanner from yylex() to scan(). Our own yylex() at the
 * bottom of this file wraps it and is what the parser calls. */
#define YY_DECL static int scan(void)
YY_DECL;

#define MAX_INDENT   100
#define MAX_BRACKETS 200
#define TAB_WIDTH    8

static Loc cur;                     /* position after the current match */

/* Indentation. Width is measured twice, with a tab as 8 columns and as 1. If
 * the two disagree about the nesting, the file mixes tabs and spaces. */
static int indent_wide[MAX_INDENT], indent_thin[MAX_INDENT];
static int indent_top;
static int line_wide, line_thin;
static int owed_dedents;

/* Open brackets. Line ends are ignored while any is open. */
static Loc bracket_loc[MAX_BRACKETS];
static int brackets;

static bool at_end;
static int last_token;

static StrBuf triple_text;
static Loc triple_loc;
static char triple_quote;

static void advance(void);
static void measure_indent(const char *text);
static int  start_line(void);
static int  end_line(void);
static void open_bracket(void);
static void close_bracket(void);
static int  word(const char *text);
static int  integer(const char *digits, int base);
static int  floating(const char *text);
static int  string(const char *text, int len, Loc loc);
static int  update(Op op);

/* Runs before every rule's action: updates the line and column of the token. */
#define YY_USER_ACTION advance();
%}

/* Named patterns used in the rules below. Python allows _ between digits (1_000). */
DIGITS   [0-9](_?[0-9])*
EXP      [eE][+-]?{DIGITS}
FLOAT    ({DIGITS}\.{DIGITS}?|\.{DIGITS}){EXP}?|{DIGITS}{EXP}
NAME     [A-Za-z_][A-Za-z0-9_]*

%%

 /* ---- start of a line ------------------------------------------------- */

 /* Start of a line: blank and comment-only lines never change the indentation. */
<BOL>[ \t\f]*\n             { line_wide = line_thin = 0; /* blank line */ }
<BOL>[ \t\f]*"#"[^\n]*      { /* comment on its own line */ }
 /* Leading spaces/tabs: remember how wide they are. */
<BOL>[ \t\f]+               { measure_indent(yytext); }
 /* First real character of the line: put it back (yyless), compare the width */
 /* with the indent stack, and return INDENT or DEDENT if the block changed. */
<BOL>[^ \t\f\n#]            {
                                int tok;
                                yyless(0);
                                cur = yylloc;
                                BEGIN(INITIAL);
                                tok = start_line();
                                if (tok) return tok;
                            }

 /* ---- spacing --------------------------------------------------------- */

 /* Spaces inside a line and comments are skipped. */
[ \t\f]+                    { }
"#"[^\n]*                   { }
\\\n                        { /* line continuation */ }
 /* End of a line gives NEWLINE, except inside ( ) or [ ], so a call can span lines. */
\n                          { if (!brackets) return end_line(); }

 /* ---- names and numbers ----------------------------------------------- */

 /* Identifier or keyword: word() looks it up in the keyword table. */
{NAME}                      { return word(yytext); }

 /* Integers in hex, octal, binary and decimal, then floats such as 2.5e3. */
0[xX](_?[0-9a-fA-F])+       { return integer(yytext + 2, 16); }
0[oO](_?[0-7])+             { return integer(yytext + 2, 8); }
0[bB](_?[01])+              { return integer(yytext + 2, 2); }
{DIGITS}                    { return integer(yytext, 10); }
{FLOAT}                     { return floating(yytext); }
 /* A number glued to letters (12abc) is a lexical error. Report it and return */
 /* INT 0 anyway, so the parser can go on and find more errors in one run. */
({DIGITS}|{FLOAT})[A-Za-z0-9_]+ {
                                diag_error(yylloc, "invalid number '%s'", yytext);
                                yylval.ival = 0;
                                return INT;
                            }

 /* ---- strings --------------------------------------------------------- */

 /* Triple-quoted string: switch to the TRIPLE start condition until it closes. */
\"\"\"|\'\'\'               {
                                triple_quote = yytext[0];
                                triple_loc = yylloc;
                                triple_text.len = 0;
                                if (triple_text.data) triple_text.data[0] = '\0';
                                BEGIN(TRIPLE);
                            }
 /* Normal strings in double or single quotes. string() turns escapes such as */
 /* backslash-n into the real characters. */
\"([^\"\\\n]|\\(.|\n))*\"   { return string(yytext + 1, yyleng - 2, yylloc); }
\'([^\'\\\n]|\\(.|\n))*\'   { return string(yytext + 1, yyleng - 2, yylloc); }
 /* A quote with no closing quote on the same line: error, but keep the text. */
\"([^\"\\\n]|\\.)*          |
\'([^\'\\\n]|\\.)*          {
                                diag_error(yylloc, "string is never closed");
                                return string(yytext + 1, yyleng - 1, yylloc);
                            }
[fFrRbBuU]{1,2}/[\"\']      {
                                diag_error(yylloc, "string prefix '%s' is not supported", yytext);
                            }

<TRIPLE>\"\"\"|\'\'\'       {
                                if (yytext[0] == triple_quote) {
                                    BEGIN(INITIAL);
                                    return string(sb_str(&triple_text),
                                                  (int)triple_text.len, triple_loc);
                                }
                                sb_text(&triple_text, yytext);
                            }
<TRIPLE>[^\\\"\']+          |
<TRIPLE>\\(.|\n)            |
<TRIPLE>.                   { sb_text(&triple_text, yytext); }
<TRIPLE><<EOF>>             {
                                diag_error(triple_loc, "triple-quoted string is never closed");
                                BEGIN(INITIAL);
                                return END;
                            }

 /* ---- operators ------------------------------------------------------- */

 /* OPERATORS. Longer operators are listed first, and Flex always takes the */
 /* longest match, so **= is one token and never ** followed by =. */
 /* Update operators all become one token, AUGASSIGN, carrying which one it was. */
"+="                        { return update(OP_ADD); }
"-="                        { return update(OP_SUB); }
"*="                        { return update(OP_MUL); }
"/="                        { return update(OP_DIV); }
"//="                       { return update(OP_FLOORDIV); }
"%="                        { return update(OP_MOD); }
"**="                       { return update(OP_POW); }
 /* Two-character operators get their own token names (declared in parser.y). */
"->"                        { return ARROW; }
"=="                        { return EQ; }
"!="                        { return NE; }
"<="                        { return LE; }
">="                        { return GE; }
"**"                        { return POW; }
"//"                        { return FLOORDIV; }
 /* One-character operators and delimiters: the character itself is the token. */
[-+*/%<>=:,.@]              { return yytext[0]; }
 /* Brackets are counted so that line ends inside them are ignored. */
[(\[]                       { open_bracket(); return yytext[0]; }
[)\]]                       { close_bracket(); return yytext[0]; }

 /* Python operators Krait does not support: report an error and skip them. */
[&|^~;{}]|"<<"|">>"|":="|"..." |
[&|^]=|"<<="|">>="          { diag_error(yylloc, "'%s' is not supported", yytext); }

 /* ---- anything else --------------------------------------------------- */

[\x80-\xFF]+                { diag_error(yylloc, "only English letters, digits and _ are allowed outside strings"); }
 /* Any other character (for example $) is a lexical error. The scanner */
 /* reports it and carries on. */
.                           { diag_error(yylloc, "unexpected character '%s'", yytext); }
<INITIAL,BOL><<EOF>>        { return END; }

%%

/* ---- positions and indentation ------------------------------------------ */

static void advance(void)
{
    yylloc = cur;
    for (int i = 0; i < yyleng; i++) {
        if (yytext[i] == '\n') {
            cur.line++;
            cur.col = 1;
        } else {
            cur.col++;
        }
    }
}

/* Width of the indentation, counted twice: with a tab as 8 columns (wide) and
 * as 1 column (thin). If the two give different nesting, tabs and spaces are
 * mixed in a way that could mean two things, which is an error. */
static void measure_indent(const char *text)
{
    line_wide = line_thin = 0;
    for (; *text; text++) {
        if (*text == '\f') {
            line_wide = line_thin = 0;
        } else if (*text == '\t') {
            line_wide = (line_wide / TAB_WIDTH + 1) * TAB_WIDTH;
            line_thin++;
        } else {
            line_wide++;
            line_thin++;
        }
    }
}

static int sign(int n)
{
    return (n > 0) - (n < 0);
}

/* Compare this line's indentation with the open blocks. Returns INDENT,
 * DEDENT, or 0 when the line continues the current block. */
static int start_line(void)
{
    int top = indent_top;

    while (top > 0 && line_wide < indent_wide[top])
        top--;
    if (sign(line_wide - indent_wide[top]) != sign(line_thin - indent_thin[top])) {
        diag_error(yylloc, "indentation mixes tabs and spaces");
        return 0;
    }

    if (line_wide > indent_wide[top]) {
        if (top < indent_top) {
            diag_error(yylloc, "unindent does not match any outer block");
        } else if (top + 1 == MAX_INDENT) {
            diag_error(yylloc, "too many nested blocks");
        } else {
            indent_top++;
            indent_wide[indent_top] = line_wide;
            indent_thin[indent_top] = line_thin;
            return INDENT;
        }
    }

    owed_dedents = indent_top - top;
    indent_top = top;
    if (owed_dedents > 0) {
        owed_dedents--;
        return DEDENT;
    }
    return 0;
}

/* A NEWLINE token, then go back to measuring indentation on the next line. */
static int end_line(void)
{
    BEGIN(BOL);
    line_wide = line_thin = 0;
    return NEWLINE;
}

static void open_bracket(void)
{
    if (brackets < MAX_BRACKETS)
        bracket_loc[brackets] = yylloc;
    brackets++;
}

static void close_bracket(void)
{
    if (brackets > 0)
        brackets--;
}

/* ---- token values -------------------------------------------------------- */

static const struct { const char *text; int token; } keywords[] = {
    {"and", AND}, {"break", BREAK}, {"class", CLASS}, {"continue", CONTINUE},
    {"def", DEF}, {"elif", ELIF}, {"else", ELSE}, {"False", FALSE},
    {"for", FOR}, {"from", FROM}, {"global", GLOBAL}, {"if", IF},
    {"import", IMPORT}, {"in", IN}, {"is", IS}, {"None", NONE}, {"not", NOT},
    {"or", OR}, {"pass", PASS}, {"return", RETURN}, {"True", TRUE},
    {"while", WHILE},
};

/* Python keywords that Krait does not support. */
static const char *const reserved[] = {
    "as", "assert", "async", "await", "del", "except", "finally", "lambda",
    "nonlocal", "raise", "try", "with", "yield",
};

/* A name: a keyword token if it is in the table, an error if it is a Python
 * keyword Krait leaves out, otherwise a NAME token with the text as value. */
static int word(const char *text)
{
    for (size_t i = 0; i < sizeof keywords / sizeof keywords[0]; i++)
        if (strcmp(text, keywords[i].text) == 0)
            return keywords[i].token;

    for (size_t i = 0; i < sizeof reserved / sizeof reserved[0]; i++)
        if (strcmp(text, reserved[i]) == 0)
            diag_error(yylloc, "'%s' is not supported", text);

    yylval.str = xstrndup(text, strlen(text));
    return NAME;
}

static char *without_underscores(const char *text)
{
    StrBuf sb = {0};
    for (; *text; text++)
        if (*text != '_')
            sb_add(&sb, *text);
    return sb.data;
}

/* Value of an integer literal. Krait's int is 32-bit, so larger values are
 * errors, and 0123 is an error as in Python 3. */
static int integer(const char *digits, int base)
{
    char *clean = without_underscores(digits);
    unsigned long long value;

    errno = 0;
    value = strtoull(clean, NULL, base);
    /* 2147483648 is let through so that -2147483648 can be written. The
     * semantic phase rejects it without the minus sign. */
    if (errno == ERANGE || value > 2147483648ULL) {
        diag_error(yylloc, "integer is too large for 32 bits");
        value = 0;
    } else if (base == 10 && clean[0] == '0' && value != 0) {
        diag_error(yylloc, "a decimal integer cannot start with 0");
    }
    yylval.ival = (long long)value;
    return INT;
}

static int floating(const char *text)
{
    yylval.fval = strtod(without_underscores(text), NULL);
    return FLOAT;
}

/* Turn the text between the quotes into the string's value. */
static int string(const char *text, int len, Loc loc)
{
    StrBuf sb = {0};
    const char *p = text, *end = text + len;

    while (p < end) {
        static const char from[] = "ntr\\'\"abfv";
        static const char to[]   = "\n\t\r\\'\"\a\b\f\v";
        const char *simple;

        if (*p != '\\' || p + 1 == end) {
            sb_add(&sb, *p++);
            continue;
        }
        p++;
        simple = strchr(from, *p);
        if (simple) {
            sb_add(&sb, to[simple - from]);
            p++;
        } else if (*p == '\n') {
            p++;
        } else if (*p == 'x' || (*p >= '0' && *p <= '7')) {
            char digits[4] = "";
            bool hex = *p == 'x';
            char *stop;
            long code;

            if (hex) p++;
            for (int i = 0; i < (hex ? 2 : 3) && p + i < end; i++)
                digits[i] = p[i];
            code = strtol(digits, &stop, hex ? 16 : 8);
            if (hex && stop - digits != 2)
                diag_error(loc, "\\x needs two hexadecimal digits");
            else if (code == 0 || code > 127)
                diag_error(loc, "character escapes must be between 1 and 127");
            else
                sb_add(&sb, (char)code);
            p += stop - digits;
        } else if (*p == 'u' || *p == 'U' || *p == 'N') {
            diag_error(loc, "escape '\\%c' is not supported", *p);
            p++;
        } else {
            sb_add(&sb, '\\');      /* Python keeps unknown escapes as written */
        }
    }
    yylval.str = xstrndup(sb_str(&sb), sb.len);
    yylloc = loc;
    return STRING;
}

/* +=, -= and so on: one token AUGASSIGN, with the operator as its value. */
static int update(Op op)
{
    yylval.op = op;
    return AUGASSIGN;
}

/* ---- interface ----------------------------------------------------------- */

/* Start scanning a new file: empty indent stack, no open brackets, and the
 * first line starts in the BOL state so its indentation is measured. */
void lexer_init(const char *source)
{
    cur = (Loc){1, 1};
    indent_top = owed_dedents = brackets = 0;
    indent_wide[0] = indent_thin[0] = 0;
    line_wide = line_thin = 0;
    at_end = false;
    last_token = NEWLINE;
    yy_scan_string(source);
    BEGIN(BOL);
}

/* The function the parser calls for each token.
 * 1. If a line closed several blocks, hand out the DEDENTs still owed.
 * 2. Otherwise ask the Flex scanner, scan(), for the next token.
 * 3. At the end of the file, add a final NEWLINE and one DEDENT for each
 *    block still open, and report a bracket that was never closed. */
int yylex(void)
{
    int tok;

    if (owed_dedents > 0) {
        owed_dedents--;
        tok = DEDENT;
    } else {
        tok = at_end ? END : scan();
    }

    if (tok == END) {
        if (!at_end && brackets > 0) {
            Loc open = bracket_loc[brackets <= MAX_BRACKETS ? brackets - 1 : MAX_BRACKETS - 1];
            diag_error(open, "bracket is never closed");
        }
        at_end = true;
        yylloc = cur;
        if (last_token != NEWLINE && last_token != DEDENT) {
            tok = NEWLINE;
        } else if (indent_top > 0) {
            indent_top--;
            tok = DEDENT;
        }
    }
    last_token = tok;
    return tok;
}

static const char *token_kind(int tok)
{
    switch (tok) {
    case NAME:    return "NAME";
    case INT:     return "INT";
    case FLOAT:   return "FLOAT";
    case STRING:  return "STRING";
    case NEWLINE: return "NEWLINE";
    case INDENT:  return "INDENT";
    case DEDENT:  return "DEDENT";
    case '(': case ')': case '[': case ']': case ':': case ',': case '.':
    case ARROW:   return "DELIMITER";
    case AUGASSIGN: case EQ: case NE: case LE: case GE: case POW: case FLOORDIV:
        return "OPERATOR";
    default:
        return tok < 256 ? "OPERATOR" : "KEYWORD";
    }
}

/* --tokens: print every token with its line, column, kind and value. */
void lexer_dump(void)
{
    int tok, count = 0;

    printf("%-8s %-10s %s\n", "LINE:COL", "TOKEN", "VALUE");
    while ((tok = yylex()) != END) {
        const char *value = yytext;

        if (tok == NEWLINE || tok == INDENT || tok == DEDENT)
            value = "";
        else if (tok == STRING)
            value = quoted(yylval.str);
        printf("%-8s %-10s %s\n", format("%d:%d", yylloc.line, yylloc.col),
               token_kind(tok), value);
        count++;
    }
    printf("%d tokens\n", count);
}
