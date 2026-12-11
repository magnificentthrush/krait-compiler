/* Small helpers shared by every phase.
 *
 * The compiler is a short-lived process, so nothing it allocates is freed
 * before exit. That keeps the tree and symbol table code simple.
 */
#ifndef KRAIT_UTIL_H
#define KRAIT_UTIL_H

#include <stddef.h>

/* A position in the source file. Lines and columns start at 1. */
typedef struct Loc {
    int line;
    int col;
} Loc;

/* Growable array of pointers. */
typedef struct List {
    void **items;
    int count;
    int cap;
} List;

/* Growable string. */
typedef struct StrBuf {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

void *xalloc(size_t size);                  /* zeroed memory, exits if out of memory */
char *xstrndup(const char *text, size_t n);
char *format(const char *fmt, ...);         /* printf into a new string */

List *list_new(void);
List *list_add(List *list, void *item);     /* returns list, for use in grammar actions */

void sb_add(StrBuf *sb, char c);
void sb_text(StrBuf *sb, const char *text);
const char *sb_str(StrBuf *sb);             /* the text so far, never NULL */

/* Text as a double-quoted literal with escapes, for printing tokens and trees. */
char *quoted(const char *text);

#endif
