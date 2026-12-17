/* DIAGNOSTICS: errors and warnings from every phase. Messages are collected
 * first, then printed sorted by position with the source line and a caret. */
#include "diag.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One error or warning. */
typedef struct Message {
    Loc loc;
    bool is_error;
    int order;          /* keeps messages at the same position in report order */
    char text[512];
} Message;

static const char *file_name;
static const char *source_text;
static List messages;

/* Start a new file: remember its name and text, forget old messages. */
void diag_init(const char *filename, const char *source)
{
    file_name = filename;
    source_text = source;
    messages.count = 0;
}

/* Store a message, formatted like printf. */
static void add(Loc loc, bool is_error, const char *fmt, va_list args)
{
    Message *m = xalloc(sizeof(Message));
    m->loc = loc;
    m->is_error = is_error;
    m->order = messages.count;
    vsnprintf(m->text, sizeof m->text, fmt, args);
    list_add(&messages, m);
}

/* Report an error. Compilation goes on so that more errors can be found, but
 * main() stops before the next phase. */
void diag_error(Loc loc, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    add(loc, true, fmt, args);
    va_end(args);
}

/* Report a warning. Warnings never stop compilation. */
void diag_warn(Loc loc, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    add(loc, false, fmt, args);
    va_end(args);
}

/* Number of errors so far (warnings are not counted). */
int diag_error_count(void)
{
    int n = 0;
    for (int i = 0; i < messages.count; i++)
        n += ((Message *)messages.items[i])->is_error;
    return n;
}

/* Used by the parser to report only the first syntax error of a line. */
bool diag_error_on_line(int line)
{
    for (int i = 0; i < messages.count; i++) {
        Message *m = messages.items[i];
        if (m->is_error && m->loc.line == line)
            return true;
    }
    return false;
}

/* diag_mark() and diag_rewind() let a phase try something and take back the
 * messages it produced (used when guessing the type of a field). */
int diag_mark(void)
{
    return messages.count;
}

void diag_rewind(int mark)
{
    messages.count = mark;
}

/* Sort order: line, then column, then the order the messages were made. */
static int by_position(const void *a, const void *b)
{
    const Message *x = *(Message *const *)a;
    const Message *y = *(Message *const *)b;
    if (x->loc.line != y->loc.line) return x->loc.line - y->loc.line;
    if (x->loc.col != y->loc.col)   return x->loc.col - y->loc.col;
    return x->order - y->order;
}

/* Print the source line and a caret under the column. */
static void show_source(Loc loc)
{
    const char *p = source_text;
    int len = 0;

    for (int line = 1; line < loc.line; line++) {
        p = strchr(p, '\n');
        if (!p) return;
        p++;
    }
    while (p[len] && p[len] != '\n') len++;
    if (len == 0) return;

    fprintf(stderr, "%5d | ", loc.line);
    for (int i = 0; i < len; i++)
        fputc(p[i] == '\t' ? ' ' : p[i], stderr);
    fprintf(stderr, "\n      | %*s^\n", loc.col - 1, "");
}

/* Print all messages as file:line:col: error: text, each followed by the
 * source line and a caret, then the totals. */
void diag_flush(void)
{
    int errors = diag_error_count();
    int warnings = messages.count - errors;

    if (messages.count == 0) return;
    qsort(messages.items, (size_t)messages.count, sizeof(void *), by_position);
    for (int i = 0; i < messages.count; i++) {
        Message *m = messages.items[i];
        fprintf(stderr, "%s:%d:%d: %s: %s\n", file_name, m->loc.line, m->loc.col,
                m->is_error ? "error" : "warning", m->text);
        show_source(m->loc);
    }
    fprintf(stderr, "%d error%s, %d warning%s\n", errors, errors == 1 ? "" : "s",
            warnings, warnings == 1 ? "" : "s");
    messages.count = 0;
}
