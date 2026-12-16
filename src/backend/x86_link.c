/* Turning the assembly into a program: gcc assembles it and links it with the
 * runtime library, which the Makefile builds as krait_runtime.o next to
 * krait.exe.
 *
 *   KRAIT_CC        the C compiler to use, gcc by default
 *   KRAIT_RUNTIME   the runtime object to link, if it is somewhere else
 */
#include "x86.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

/* The folder krait itself runs from, ending in a slash. */
static char *own_folder(void)
{
    char path[4096] = "";
#ifdef _WIN32
    GetModuleFileNameA(NULL, path, sizeof path);
#else
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    path[n > 0 ? n : 0] = '\0';
#endif
    char *slash = strrchr(path, '/'), *back = strrchr(path, '\\');
    if (back > slash)
        slash = back;
    return slash ? xstrndup(path, slash - path + 1) : xstrndup("", 0);
}

static bool exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

/* Run a program with its arguments and wait for it. Returns its exit code, or -1. */
static int run_program(const char **argv)
{
    fflush(stdout);
    fflush(stderr);
#ifdef _WIN32
    /* spawn joins the arguments with spaces, so quote them */
    const char *quoted_argv[16];
    int i = 0;
    for (; argv[i] && i < 15; i++)
        quoted_argv[i] = strchr(argv[i], ' ') ? format("\"%s\"", argv[i]) : argv[i];
    quoted_argv[i] = NULL;
    intptr_t code = _spawnvp(_P_WAIT, argv[0], quoted_argv);
    return (int)code;
#else
    pid_t pid = fork();
    if (pid == 0) {
        execvp(argv[0], (char **)argv);
        _exit(127);
    }
    int status;
    if (pid < 0 || waitpid(pid, &status, 0) < 0)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

bool x86_link(const char *assembly, const char *exe)
{
    const char *cc = getenv("KRAIT_CC") ? getenv("KRAIT_CC") : "gcc";
    const char *runtime = getenv("KRAIT_RUNTIME");
    if (!runtime)
        runtime = format("%skrait_runtime.o", own_folder());
    if (!exists(runtime)) {
        fprintf(stderr, "krait: cannot find the runtime library %s; build it with mingw32-make\n",
                runtime);
        return false;
    }

    const char *asm_file = format("%s.s", exe);
    FILE *f = fopen(asm_file, "w");
    if (!f) {
        fprintf(stderr, "krait: cannot write %s\n", asm_file);
        return false;
    }
    fputs(assembly, f);
    fclose(f);

    const char *argv[] = {cc, "-o", exe, asm_file, runtime, "-lm", NULL};
    int code = run_program(argv);
    remove(asm_file);
    if (code != 0) {
        fprintf(stderr, code < 0 ? "krait: cannot start %s; is it installed and on the PATH?\n"
                                 : "krait: %s could not assemble or link the program\n", cc);
        return false;
    }
    return true;
}

int x86_run(const char *exe)
{
#ifdef _WIN32
    const char *path = exe;
#else
    const char *path = strchr(exe, '/') ? exe : format("./%s", exe);
#endif
    const char *argv[] = {path, NULL};
    int code = run_program(argv);
    if (code < 0) {
        fprintf(stderr, "krait: cannot run %s\n", exe);
        return 1;
    }
    return code;
}
