# Handoff: from Yawar to Muaz

The front end is finished. The back end has not been started: there is no
three-address code, optimizer, x86 generator or runtime library in this
repository. This page says where the work stopped and what is left to do.

## Where Yawar stopped

```
program.py -> lexer -> parser -> semantic analysis -> | -> three-address code -> optimizer -> x86 -> program.exe
              done     done      done                 |    Muaz starts here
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
finished yet". **Your work starts by replacing its body.**

## What is left for you

| Step | Issue | Result | Rubric |
|------|-------|--------|--------|
| 1 | [#8](https://github.com/magnificentthrush/krait-compiler/issues/8) | Three-address code for expressions and control flow | Intermediate 15% |
| 2 | [#9](https://github.com/magnificentthrush/krait-compiler/issues/9) | Three-address code for functions, strings, lists and classes | (same 15%) |
| 3 | [#10](https://github.com/magnificentthrush/krait-compiler/issues/10) | Optimizer | Optimization 10% |
| 4 | [#11](https://github.com/magnificentthrush/krait-compiler/issues/11) | x86 assembly | Machine code 15% |
| 5 | [#12](https://github.com/magnificentthrush/krait-compiler/issues/12) | Runtime library and the `.exe` | (same 15%) |
| 6 | [#13](https://github.com/magnificentthrush/krait-compiler/issues/13) | Tests against real Python | |
| 7 | [#14](https://github.com/magnificentthrush/krait-compiler/issues/14) | Report items 5, 6 and 7 | Report |
| Together | [#15](https://github.com/magnificentthrush/krait-compiler/issues/15) | Final report and demo | |

Each issue has its own task list. Steps 3 and 4 both only read three-address
code, so you can do them in either order.

## Before you start

1. Install MinGW gcc, Python 3 and WinFlexBison (`winget install WinFlexBison.win_flex_bison`).
2. Build with `mingw32-make`, then run `mingw32-make test`. All 34 checks should pass.
3. Read [LANGUAGE.md](LANGUAGE.md), then [AST.md](AST.md). AST.md is the important one: it
   lists everything you can rely on, such as both sides of `+` always having the same type.
4. Look at what you will receive for a real program:

```
build\krait.exe --typed-ast examples\functions.py
build\krait.exe --symbols examples\functions.py
```

## Step by step

### Step 1: three-address code, basics (#8)

- Decide your instruction format first. Everything after this step depends on it.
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

### Step 3: optimizer (#10)

- Read your three-address code and write better three-address code.
- Add one optimization at a time, each with a before and after test.
- Add a `--no-opt` option, so that step 6 can compare both. It needs a field in
  `BackendOptions` and one line in the `flags` table of `src/main.c`.

### Step 4: x86 assembly (#11)

- Symbols already have `size` and `offset`. With a normal stack frame, a parameter is at
  `8 + offset(%ebp)`.
- Check each output with `gcc -c file.s` before you go on.

### Step 5: runtime library and .exe (#12)

- Write the helper functions that compiled programs call, in C.
- Put them in a new folder such as `runtime/`, not in `src/`. Everything in `src/` is linked into
  the compiler itself.
- Finish `-o` and `--run`. They already set `options->output` and `options->run`.

### Step 6: tests (#13) and step 7: report (#14)

- To test a phase, add a folder such as `tests/tac` and one line in `PHASES` in
  `tests/run_tests.py`. `python tests/run_tests.py --update` saves the expected output; read it
  before you commit it.
- Use `docs/report/front-end.md` as the model for `docs/report/back-end.md`.

## Things that will save you time

- **New `.c` files in `src/backend` are compiled automatically.** The file name must not repeat one
  from another folder, so `src/backend/util.c` would clash with `src/common/util.c`.
- **gcc on Windows puts `_` before C names.** In assembly, `printf` is `_printf`.
- **The desktop window needs no changes.** Its Three-address code, Optimized, Assembly and Run tabs
  show your output as soon as the flags work.
- **Python rules matter.** `-7 // 2` is `-4`, and `for` over a `range` keeps its own counter. The
  full list is at the end of [AST.md](AST.md).
- `src/common/util.h` has a growable list, a string builder and `format()`, which you can use.

## Working together

- Work on one branch per issue, for example `issue-8-tac`, and merge it when the tests pass.
- Write `Closes #8` in the commit message, so the issue closes by itself.
- You should not need to change `src/frontend`. If something there is wrong or missing, open an
  issue for Yawar.

## You are finished when

- [ ] Every program in `examples/` compiles to an `.exe` and prints the same as Python
- [ ] `--tac`, `--tac-opt` and `--asm` work for every example
- [ ] The tests pass with and without the optimizer
- [ ] `docs/report/back-end.md` covers report items 5, 6 and 7
- [ ] Issues 8 to 14 are closed
