/* Command line of the Krait compiler. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ast.h"
#include "backend.h"
#include "diag.h"
#include "lexer.h"
#include "sema.h"
#include "symtab.h"

/* Help text printed by --help and after a wrong command line. */
static const char usage[] =
    "usage: krait [options] file.py\n"
    "\n"
    "Show a phase (more than one is allowed):\n"
    "  --tokens      token table from the lexer\n"
    "  --ast         syntax tree from the parser\n"
    "  --symbols     symbol tables\n"
    "  --typed-ast   syntax tree after type checking\n"
    "  --tac         three-address code\n"
    "  --tac-opt     three-address code after optimization\n"
    "  --asm         x86 assembly\n"
    "  --all         all of the above\n"
    "\n"
    "Build:\n"
    "  (no option)   compile file.py to file.exe\n"
    "  -o FILE       choose the name of the .exe\n"
    "  --run         compile, then run the program\n"
    "  --check       only look for errors\n"
    "  --no-opt      do not optimize the three-address code\n"
    "\n"
    "  --help, --version\n"
    "\n"
    "Exit code: 0 success, 1 errors in the program, 2 wrong usage.\n";

/* What the command line asked for. BackendOptions holds the flags for the
 * back end (TAC, optimizer, x86, linking, --run). */
typedef struct Options {
    const char *file;
    bool tokens, ast, symbols, typed_ast;
    bool check;
    BackendOptions backend;
} Options;

/* Bad command line: print the problem and the usage, exit with code 2. */
static void wrong_usage(const char *message, const char *detail)
{
    fprintf(stderr, "krait: %s%s\n\n%s", message, detail, usage);
    exit(2);
}

/* Read the command line. Each --phase flag sets one boolean; --all sets every
 * phase flag. Anything not starting with '-' is the source file. */
static Options read_options(int argc, char **argv)
{
    Options o = {0};

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        bool all = strcmp(arg, "--all") == 0;
        bool known = all;

        struct { const char *name; bool *flag; bool in_all; } flags[] = {
            {"--tokens", &o.tokens, true},     {"--ast", &o.ast, true},
            {"--symbols", &o.symbols, true},   {"--typed-ast", &o.typed_ast, true},
            {"--tac", &o.backend.show_tac, true},
            {"--tac-opt", &o.backend.show_optimized, true},
            {"--asm", &o.backend.show_asm, true},
            {"--check", &o.check, false},      {"--run", &o.backend.run, false},
            {"--no-opt", &o.backend.no_opt, false},
        };
        for (size_t f = 0; f < sizeof flags / sizeof flags[0]; f++) {
            if (strcmp(arg, flags[f].name) == 0 || (all && flags[f].in_all)) {
                *flags[f].flag = true;
                known = true;
            }
        }
        if (known)
            continue;

        if (strcmp(arg, "--help") == 0) {
            printf("%s", usage);
            exit(0);
        } else if (strcmp(arg, "--version") == 0) {
            printf("Krait 1.0, a compiler for a typed subset of Python (target: 32-bit x86)\n");
            exit(0);
        } else if (strcmp(arg, "-o") == 0) {
            if (++i == argc)
                wrong_usage("-o needs a file name", "");
            o.backend.output = argv[i];
        } else if (arg[0] == '-') {
            wrong_usage("unknown option ", arg);
        } else if (o.file) {
            wrong_usage("only one file can be compiled, found also ", arg);
        } else {
            o.file = arg;
        }
    }
    if (!o.file)
        wrong_usage("no file given", "");
    return o;
}

/* Read the whole file, turning \r\n into \n and dropping a UTF-8 byte order
 * mark, so that later phases only ever see one kind of line ending. */
static const char *read_source(const char *path)
{
    FILE *f = fopen(path, "rb");
    StrBuf sb = {0};
    const char *text;
    int c;

    if (!f) {
        fprintf(stderr, "krait: cannot open '%s'\n", path);
        exit(2);
    }
    while ((c = fgetc(f)) != EOF) {
        if (c == '\0') {
            fprintf(stderr, "krait: '%s' is not a text file\n", path);
            exit(2);
        }
        if (c != '\r')
            sb_add(&sb, (char)c);
    }
    fclose(f);
    text = sb_str(&sb);
    return strncmp(text, "\xEF\xBB\xBF", 3) == 0 ? text + 3 : text;
}

/* "dir/fact.py" -> "dir/fact.exe" */
static char *default_output(const char *file)
{
    size_t len = strlen(file);
    if (len > 3 && strcmp(file + len - 3, ".py") == 0)
        len -= 3;
    return format("%.*s.exe", (int)len, file);
}

/* True if more than one phase is printed. */
static bool several_phases(const Options *o)
{
    return o->tokens + o->ast + o->symbols + o->typed_ast + o->backend.show_tac +
           o->backend.show_optimized + o->backend.show_asm > 1;
}

/* Title above each phase, only needed when several are shown. */
static void title(const Options *o, const char *text)
{
    if (several_phases(o))
        printf("\n===== %s =====\n\n", text);
}

/* Print the errors, if any, and stop. */
static void stop_on_errors(void)
{
    if (diag_error_count() > 0) {
        fflush(stdout);
        diag_flush();
        exit(1);
    }
}

/* THE PIPELINE. Each phase runs only if needed, and stop_on_errors() after
 * it means a program with errors never reaches the next phase:
 *   source -> lexer -> parser (AST) -> semantic analysis (typed AST)
 *          -> back end: TAC -> optimizer -> x86 -> .exe */
int main(int argc, char **argv)
{
    Options o = read_options(argc, argv);
    bool front_end_flags = o.tokens || o.ast || o.symbols || o.typed_ast;
    bool back_end_flags = o.backend.show_tac || o.backend.show_optimized || o.backend.show_asm;
    bool build = o.backend.output || o.backend.run ||
                 (!front_end_flags && !back_end_flags && !o.check);
    bool needs_analysis = o.symbols || o.typed_ast || o.check || back_end_flags || build;
    const char *source = read_source(o.file);
    Program *program;

    /* Error messages need the file name and text to show the source line. */
    diag_init(o.file, source);

    /* Phase 1, lexical analysis: only to print the tokens. The parser runs
     * the lexer itself. */
    if (o.tokens) {
        title(&o, "Tokens");
        lexer_init(source);
        lexer_dump();
        stop_on_errors();
    }
    if (!o.ast && !needs_analysis)
        return 0;

    /* Phase 2, syntax analysis: builds the syntax tree. */
    program = parse(source);
    stop_on_errors();
    if (o.ast) {                    /* before analyze(), which adds to the tree */
        title(&o, "Syntax tree");
        ast_print(program);
    }
    if (!needs_analysis)
        return 0;

    /* Phase 3, semantic analysis: scopes, symbol tables, types and casts. */
    analyze(program);
    stop_on_errors();
    if (o.symbols) {
        title(&o, "Symbol tables");
        symbols_print(program);
    }
    if (o.typed_ast) {
        title(&o, "Checked tree");
        ast_print(program);
    }
    fflush(stdout);
    diag_flush();                   /* warnings */
    if (o.check)
        printf("%s: no errors\n", o.file);

    /* Phases 4 to 7 (intermediate code, optimization, x86, linking) are in the
     * back end, reached through backend_run(). */
    if (!back_end_flags && !build)
        return 0;
    if (build && !o.backend.output)
        o.backend.output = default_output(o.file);
    o.backend.titles = several_phases(&o);
    return backend_run(program, &o.backend);
}
