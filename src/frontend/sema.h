#ifndef KRAIT_SEMA_H
#define KRAIT_SEMA_H

#include "ast.h"

/* Check the program and fill in the "sema" fields of the tree. Errors are
 * reported through diag.h. */
void analyze(Program *program);

#endif
