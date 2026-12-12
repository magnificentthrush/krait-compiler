/* Entry point of the Krait compiler. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ast.h"
#include "diag.h"
#include "lexer.h"
#include "sema.h"
#include "symtab.h"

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

int main(int argc, char **argv)
{
    const char *source;
    int errors;

    if (argc != 3) {
        fprintf(stderr, "usage: krait --tokens|--ast|--symbols|--typed-ast file.py\n");
        return 2;
    }
    source = read_source(argv[2]);
    diag_init(argv[2], source);
    if (strcmp(argv[1], "--tokens") == 0) {
        lexer_init(source);
        lexer_dump();
    } else {
        Program *program = parse(source);
        if (strcmp(argv[1], "--ast") != 0 && diag_error_count() == 0)
            analyze(program);
        if (diag_error_count() == 0) {
            if (strcmp(argv[1], "--symbols") == 0)
                symbols_print(program);
            else
                ast_print(program);
        }
    }
    errors = diag_error_count();
    diag_flush();
    return errors > 0;
}
