# Krait

A mini compiler for a statically typed subset of Python, built with Flex and
Bison. CS424 Compiler Construction term project.

```
program.py -> tokens -> syntax tree -> checked tree -> three-address code -> x86 -> program.exe
```

## Build

You need MinGW gcc and [WinFlexBison](https://github.com/lexxmark/winflexbison)
(`winget install WinFlexBison.win_flex_bison`).

```
mingw32-make
```

If your tools are named `flex` and `bison`:

```
mingw32-make FLEX=flex BISON=bison
```

Run the tests with `mingw32-make test` (needs Python 3).

## Use

Desktop window, with an editor and one tab per phase:

```
python tools/krait_gui.py
```

Command line:

```
build\krait.exe --check examples\functions.py      look for errors
build\krait.exe --tokens examples\functions.py     one phase: --tokens --ast --symbols --typed-ast --tac --tac-opt
build\krait.exe --all examples\functions.py        every phase
build\krait.exe --help
```

## Status

| Phase | State |
|-------|-------|
| Lexer, parser, semantic analysis, interface | done |
| Three-address code (`--tac`) | done, format in [src/backend/tac.h](src/backend/tac.h) |
| Optimizer (`--tac-opt`, `--no-opt`) | done |
| x86 code, linking | not started, see [docs/HANDOFF.md](docs/HANDOFF.md) |

## Folders

| Folder | Content |
|--------|---------|
| `src/common` | errors and small helpers used by every phase |
| `src/frontend` | lexer, parser, syntax tree, symbol tables, type checker |
| `src/backend` | entry point for the back end |
| `tools` | the desktop window |
| `examples` | programs to try |
| `tests` | test programs with their expected output |

## Documents

| File | Content |
|------|---------|
| [docs/HANDOFF.md](docs/HANDOFF.md) | For Muaz and Bilal: what is finished, who does what, and how to start |
| [docs/PLAN.md](docs/PLAN.md) | Architecture, work split, order of work |
| [docs/LANGUAGE.md](docs/LANGUAGE.md) | The language Krait accepts |
| [docs/AST.md](docs/AST.md) | What the back end can rely on |
| [docs/report/front-end.md](docs/report/front-end.md) | Report: front-end sections |
