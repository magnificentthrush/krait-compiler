/* x86 code generation and linking (Bilal). */
#ifndef KRAIT_X86_H
#define KRAIT_X86_H

#include "tac.h"

/* The whole program as 32-bit x86 assembly, AT&T syntax. */
char *x86_generate(const TacProgram *tac);

/* Assemble the assembly with gcc and link it with the runtime library into
 * exe. Returns true on success; prints the reason otherwise. */
bool x86_link(const char *assembly, const char *exe);

/* Run exe and return its exit code. */
int x86_run(const char *exe);

#endif
