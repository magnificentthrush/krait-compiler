/* Entry point of the back end: three-address code, then (later) x86 and linking. */
#include "backend.h"

#include <stdio.h>

#include "tac.h"

int backend_run(const Program *program, const BackendOptions *options)
{
    TacProgram *tac = tac_generate(program);

    if (options->show_tac) {
        if (options->titles)
            printf("\n===== Three-address code =====\n\n");
        tac_print(tac);
    }
    if (!options->show_optimized && !options->show_asm && !options->output)
        return 0;

    fflush(stdout);
    fprintf(stderr, "krait: the program has no errors, but code generation is not finished yet\n");
    return BACKEND_MISSING;
}
