# Handoff: the back end, for Muaz and Bilal

The front end is finished. The back end has not been started: there is no
three-address code, optimizer, x86 generator or runtime library in this
repository. This page says where the work stopped, who does what, and how to start.

## Where Yawar stopped

```
program.py -> lexer -> parser -> semantic analysis -> three-address code -> optimizer -> x86 -> program.exe
              \________ Yawar: done _____________/    \_________ Muaz __________/    \____ Bilal ____/
```

| Done | Issue | Where |
|------|-------|-------|
| Build, error messages | 1 | `Makefile`, `src/common` |
| Lexer | 2 | `src/frontend/lexer.l` |
| Parser and syntax tree | 3 | `src/frontend/parser.y`, `ast.h`, `ast.c` |
| Types and symbol tables | 4 | `types.c`, `symtab.c`, `sema_decl.c` |
| Type checking | 5 | `sema_expr.c`, `sema_stmt.c` |
| Command line and desktop window | 6 | `src/main.c`, `tools/krait_gui.py` |
| Report items 1, 2, 3, 4 and 8 | 7 | `docs/report/front-end.md` |

When a program has no errors, `main.c` calls one function:

```c
int backend_run(const Program *program, const BackendOptions *options);
```

It is in `src/backend/backend.c`. Today it only prints "code generation is not
finished yet". **The back end starts by replacing its body.**

## Who does what

| Person | Issues, in order | Work | Rubric |
|--------|------------------|------|--------|
| **Muaz** | [#8](https://github.com/magnificentthrush/krait-compiler/issues/8), [#9](https://github.com/magnificentthrush/krait-compiler/issues/9), [#10](https://github.com/magnificentthrush/krait-compiler/issues/10), [#14](https://github.com/magnificentthrush/krait-compiler/issues/14) | Three-address code, optimizer, report items 5 and 6 | Intermediate 15%, Optimization 10% |
| **Bilal** | [#12](https://github.com/magnificentthrush/krait-compiler/issues/12), [#11](https://github.com/magnificentthrush/krait-compiler/issues/11), [#13](https://github.com/magnificentthrush/krait-compiler/issues/13), [#16](https://github.com/magnificentthrush/krait-compiler/issues/16) | Runtime library, x86 and `.exe`, tests against Python, report item 7 | Machine code 15% |
| **Everyone** | [#15](https://github.com/magnificentthrush/krait-compiler/issues/15) | Final report and demo | |

Muaz's part carries more marks. Bilal's part has the runtime library, which is a
lot of code, and the tests for the whole compiler.

## How the two parts meet

Muaz produces three-address code and Bilal reads it. So the first thing to do,
together, is to **agree on the instruction format**. Muaz then pushes it as
`src/backend/tac.h` before writing anything else. Include:

- the list of instructions, and what each one means
- how variables, temporaries, constants and labels are written
- how a function call passes its arguments and returns its result
- which runtime functions are called, for example to print or to make a list

After that neither of you has to wait:

| | Muaz | Bilal |
|-|------|-------|
| Until `tac.h` is agreed | Design the format | Runtime library (#12), which needs nothing from Muaz |
| After that | Generate the code (#8, #9) | Turn each instruction into x86 (#11), starting with the ones Muaz has finished |
| Then | Optimizer (#10) | Linking and `--run` (#12), tests (#13) |

The optimizer reads and writes the same format, so Bilal's code works with or without it.

### Whose file is it?

| Files | Owner |
|-------|-------|
| `tac.h` | Muaz, but tell Bilal before changing it |
| Other three-address code and optimizer files in `src/backend` | Muaz |
| x86 and linking files in `src/backend`, and the `runtime` folder | Bilal |
| `backend.c`, the `flags` table in `src/main.c`, `PHASES` in `tests/run_tests.py` | Shared: keep changes small, and pull before you edit |

Keep `backend_run()` short. It should only call functions from your own files.

## Before you start (both)

1. Install MinGW gcc, Python 3 and WinFlexBison (`winget install WinFlexBison.win_flex_bison`).
2. Build with `mingw32-make`, then run `mingw32-make test`. All 34 checks should pass.
3. Read [LANGUAGE.md](LANGUAGE.md), then [AST.md](AST.md). Muaz needs all of AST.md. Bilal needs
   mostly the parts on types, storage, creating an object, and Python rules.
4. Look at what the front end gives you for a real program:

```
build\krait.exe --typed-ast examples\functions.py
build\krait.exe --symbols examples\functions.py
```

## Muaz: step by step

### Step 1: three-address code, basics (#8)

- Agree on the format with Bilal and push `tac.h`.
- Write a function that walks one `Expr` and one that walks one `Stmt`, with a `switch` on
  `kind`. The printer in `src/frontend/ast.c` visits every kind of node, so use it as a map.
- Start with programs that have only assignments, `if` and loops. Every file in `examples/` uses
  `print`, so they need step 2 first. Write small test programs of your own.
- `--tac` already sets `options->show_tac`. Print your code when it is true.

### Step 2: three-address code, the rest (#9)

Try the examples in this order, because each one needs more than the one before:

| Example | New things it needs |
|---------|---------------------|
| `basics.py` | `print`, `len`, joining strings |
| `functions.py` | functions, recursion, a global variable |
| `lists.py` | lists, indexing, `append`, `pop`, looping over a list |
| `classes.py` | objects, fields, methods, `None` |

Tell Bilal when each example works, so the x86 code can follow in the same order.

### Step 3: optimizer (#10)

- Read your three-address code and write better three-address code.
- Add one optimization at a time, each with a before and after test.
- Add a `--no-opt` option, which Bilal's tests need. It takes a field in `BackendOptions` and one
  line in the `flags` table of `src/main.c`.

### Step 4: report items 5 and 6 (#14)

Write `docs/report/intermediate-code.md`, using `docs/report/front-end.md` as the model.

## Bilal: step by step

### Step 1: runtime library (#12, first part)

- Write the helper functions that compiled programs call, in C: printing, strings, lists, memory
  for objects, and Python's rules for `//`, `%` and `**`.
- Put them in a new folder such as `runtime/`, not in `src/`. Everything in `src/` is linked into
  the compiler itself.
- Test them with a small C program of your own. You do not need the compiler for this.

### Step 2: x86 assembly (#11)

- Start when `tac.h` is pushed. Until Muaz's generator is ready, build a few instructions by hand
  in C and translate those.
- Symbols already have `size` and `offset`. With a normal stack frame, a parameter is at
  `8 + offset(%ebp)`.
- Check each output with `gcc -c file.s` before you go on.
- `--asm` already sets `options->show_asm`.

### Step 3: the .exe (#12, second part)

Finish `-o` and `--run`: save the assembly, then let gcc assemble it and link it with your library.
The flags already set `options->output` and `options->run`.

### Step 4: tests against Python (#13)

Compile each example, run it, and compare its output with real Python, with and without `--no-opt`.

### Step 5: report item 7 (#16)

Write `docs/report/machine-code.md`, using `docs/report/front-end.md` as the model.

## Things that will save you time

- **New `.c` files in `src/backend` are compiled automatically.** The file name must not repeat one
  from another folder, so `src/backend/util.c` would clash with `src/common/util.c`.
- **gcc on Windows puts `_` before C names.** In assembly, `printf` is `_printf`.
- **The desktop window needs no changes.** Its Three-address code, Optimized, Assembly and Run tabs
  show your output as soon as the flags work.
- **Python rules matter.** `-7 // 2` is `-4`, and `for` over a `range` keeps its own counter. The
  full list is at the end of [AST.md](AST.md).
- **To test a phase,** add a folder such as `tests/tac` and one line in `PHASES` in
  `tests/run_tests.py`. `python tests/run_tests.py --update` saves the expected output; read it
  before you commit it.
- `src/common/util.h` has a growable list, a string builder and `format()`, which you can use.

## Working together

- Work on one branch per issue, for example `issue-8-tac`, and merge it when the tests pass.
- Write `Closes #8` in the commit message, so the issue closes by itself.
- You should not need to change `src/frontend`. If something there is wrong or missing, open an
  issue for Yawar.

## The back end is finished when

**Muaz**

- [x] `--tac` and `--tac-opt` work for every example
- [x] `docs/report/intermediate-code.md` covers report items 5 and 6
- [x] Issues 8, 9, 10 and 14 are closed

**Bilal**

- [x] `--asm` works for every example
- [x] Every program in `examples/` compiles to an `.exe` and prints the same as Python, with and
      without the optimizer
- [x] `docs/report/machine-code.md` covers report item 7
- [ ] Issues 11, 12, 13 and 16 are closed (when this branch is merged)
