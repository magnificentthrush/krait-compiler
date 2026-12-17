/* Small helpers used by every phase: memory, growing lists and strings. */
#include "util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* calloc that never returns NULL: memory comes back zeroed, and running out
 * of memory stops the compiler. Memory is never freed; the compiler is a
 * short-lived program, so this keeps the code simple. */
void *xalloc(size_t size)
{
    void *p = calloc(1, size ? size : 1);
    if (!p) {
        fprintf(stderr, "krait: out of memory\n");
        exit(2);
    }
    return p;
}

/* realloc with the same out-of-memory check. */
static void *grow(void *old, size_t size)
{
    void *p = realloc(old, size);
    if (!p) {
        fprintf(stderr, "krait: out of memory\n");
        exit(2);
    }
    return p;
}

/* A new string holding the first n characters of text. */
char *xstrndup(const char *text, size_t n)
{
    char *copy = xalloc(n + 1);
    memcpy(copy, text, n);
    return copy;
}

/* printf into a new string of exactly the right size. The first vsnprintf
 * only measures the length. */
char *format(const char *fmt, ...)
{
    va_list args, again;
    int len;
    char *text;

    va_start(args, fmt);
    va_copy(again, args);
    len = vsnprintf(NULL, 0, fmt, args);
    va_end(args);

    text = xalloc((size_t)len + 1);
    vsnprintf(text, (size_t)len + 1, fmt, again);
    va_end(again);
    return text;
}

/* An empty list of pointers. */
List *list_new(void)
{
    return xalloc(sizeof(List));
}

/* Append an item, doubling the capacity when the list is full. */
List *list_add(List *list, void *item)
{
    if (list->count == list->cap) {
        list->cap = list->cap ? list->cap * 2 : 8;
        list->items = grow(list->items, (size_t)list->cap * sizeof(void *));
    }
    list->items[list->count++] = item;
    return list;
}

/* String builder: append one character, keeping the text 0-terminated. */
void sb_add(StrBuf *sb, char c)
{
    if (sb->len + 2 > sb->cap) {
        sb->cap = sb->cap ? sb->cap * 2 : 64;
        sb->data = grow(sb->data, sb->cap);
    }
    sb->data[sb->len++] = c;
    sb->data[sb->len] = '\0';
}

/* Append a whole string. */
void sb_text(StrBuf *sb, const char *text)
{
    while (*text)
        sb_add(sb, *text++);
}

/* The text built so far ("" if nothing was added). */
const char *sb_str(StrBuf *sb)
{
    return sb->data ? sb->data : "";
}

/* The string in double quotes with escapes, as in the token and tree output. */
char *quoted(const char *text)
{
    StrBuf sb = {0};

    sb_add(&sb, '"');
    for (; *text; text++) {
        unsigned char c = (unsigned char)*text;
        switch (c) {
        case '\n': sb_text(&sb, "\\n"); break;
        case '\t': sb_text(&sb, "\\t"); break;
        case '\r': sb_text(&sb, "\\r"); break;
        case '"':  sb_text(&sb, "\\\""); break;
        case '\\': sb_text(&sb, "\\\\"); break;
        default:
            if (c < 32 || c == 127)
                sb_text(&sb, format("\\x%02x", c));
            else
                sb_add(&sb, (char)c);
        }
    }
    sb_add(&sb, '"');
    return sb.data;
}
