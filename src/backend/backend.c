/* Entry point of the back end: three-address code and the optimizer, then
 * (later) x86 and linking. */
#include "backend.h"

#include <stdio.h>

#include "tac.h"

static void title(const BackendOptions *options, const char *text)
{
    if (options->titles)
        printf("\n===== %s =====\n\n", text);
}

int backend_run(const Program *program, const BackendOptions *options)
{
    TacProgram *tac = tac_generate(program);
    int before = tac_count(tac);

    if (options->show_tac) {
        title(options, "Three-address code");
        tac_print(tac);
    }
    if (!options->no_opt)
        tac_optimize(tac);
    if (options->show_optimized) {
        title(options, "Optimized three-address code");
        printf("# %d instructions before optimization, %d after%s\n\n", before, tac_count(tac),
               options->no_opt ? " (--no-opt)" : "");
        tac_print(tac);
    }
    if (!options->show_asm && !options->output)
        return 0;

    fflush(stdout);
    fprintf(stderr, "krait: the program has no errors, but code generation is not finished yet\n");
    return BACKEND_MISSING;
}
