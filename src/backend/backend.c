/* Placeholder. The back end starts here (issues #8 to #12). */
#include "backend.h"

#include <stdio.h>

int backend_run(const Program *program, const BackendOptions *options)
{
    (void)program;
    (void)options;
    fflush(stdout);
    fprintf(stderr, "krait: the program has no errors, but code generation is not finished yet\n");
    return BACKEND_MISSING;
}
