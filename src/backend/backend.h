/* Entry point of the back end: intermediate code, optimizer, x86 and linking. */
#ifndef KRAIT_BACKEND_H
#define KRAIT_BACKEND_H

#include <stdbool.h>
#include "ast.h"

typedef struct BackendOptions {
    bool show_tac;              /* --tac */
    bool show_optimized;        /* --tac-opt */
    bool no_opt;                /* --no-opt: leave the three-address code as generated */
    bool show_asm;              /* --asm */
    const char *output;         /* .exe to write, or NULL to only print */
    bool run;                   /* run the .exe afterwards */
    bool titles;                /* several phases are shown: print a title above each */
} BackendOptions;

/* Returned until the back end exists. */
#define BACKEND_MISSING 3

/* The program has passed every check; docs/AST.md lists what it guarantees.
 * Returns the exit code for krait, 0 for success. */
int backend_run(const Program *program, const BackendOptions *options);

#endif
