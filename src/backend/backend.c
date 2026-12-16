/* Entry point of the back end: three-address code and the optimizer (Muaz),
 * then x86, linking and running (Bilal). */
#include "backend.h"

#include <stdio.h>

#include "tac.h"
#include "x86.h"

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

    char *assembly = x86_generate(tac);
    if (options->show_asm) {
        title(options, "x86 assembly");
        fputs(assembly, stdout);
    }
    if (!options->output)
        return 0;
    if (!x86_link(assembly, options->output))
        return 1;
    if (!options->run)
        return 0;
    if (options->titles)
        title(options, "Running the program");
    return x86_run(options->output);
}
