/* Errors and warnings from every phase.
 *
 * Messages are stored and printed together by diag_flush(), sorted by
 * position, because the semantic phase does not visit the file top to bottom.
 */
#ifndef KRAIT_DIAG_H
#define KRAIT_DIAG_H

#include <stdbool.h>
#include "util.h"

void diag_init(const char *filename, const char *source);

void diag_error(Loc loc, const char *fmt, ...);
void diag_warn(Loc loc, const char *fmt, ...);

int  diag_error_count(void);
bool diag_error_on_line(int line);

/* Try something without reporting its errors: take a mark, do the work, then
 * rewind to drop every message added since. */
int  diag_mark(void);
void diag_rewind(int mark);

void diag_flush(void);

#endif
