/* Entry point of the Krait compiler. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diag.h"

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
    if (argc != 2) {
        fprintf(stderr, "usage: krait file.py\n");
        return 2;
    }
    diag_init(argv[1], read_source(argv[1]));
    diag_flush();
    return 0;
}
