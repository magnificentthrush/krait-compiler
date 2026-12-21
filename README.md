# Krait

A mini compiler for a statically typed subset of Python, built with Flex and
Bison. CS424 Compiler Construction term project.

```
program.py -> tokens -> syntax tree -> checked tree -> three-address code -> x86 -> program.exe
```

## Build

You need a 32-bit MinGW gcc, Python 3 and
[WinFlexBison](https://github.com/lexxmark/winflexbison):

```
winget install BrechtSanders.WinLibs.POSIX.UCRT --architecture x86
winget install WinFlexBison.win_flex_bison
winget install Python.Python.3.12
```

Krait writes 32-bit x86 code, so a 64-bit gcc cannot assemble it. `gcc -dumpmachine`
should print `i686-w64-mingw32` (or `mingw32`), not `x86_64-...`. The Makefile
stops with a message if it finds a 64-bit gcc. Restart the terminal after
installing so the tools are on the PATH.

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
build\krait.exe examples\functions.py             compile to examples\functions.exe
build\krait.exe --run examples\functions.py       compile, then run it
build\krait.exe --check examples\functions.py     look for errors
build\krait.exe --tokens examples\functions.py    one phase: --tokens --ast --symbols --typed-ast --tac --tac-opt --asm
build\krait.exe --all examples\functions.py       every phase
build\krait.exe --help
```

## Status

| Phase | State |
|-------|-------|
| Lexer, parser, semantic analysis, interface | done |
| Three-address code (`--tac`) | done, format in [src/backend/tac.h](src/backend/tac.h) |
| Optimizer (`--tac-opt`, `--no-opt`) | done |
| x86 code (`--asm`), runtime library, linking (`-o`, `--run`) | done |

## Folders

| Folder | Content |
|--------|---------|
| `src/common` | errors and small helpers used by every phase |
| `src/frontend` | lexer, parser, syntax tree, symbol tables, type checker |
| `src/backend` | three-address code, optimizer, x86 code and linking |
| `runtime` | the runtime library linked into every compiled program |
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
| [docs/report/REPORT.md](docs/report/REPORT.md) | Final report (all parts merged) |
| [docs/report/Krait_Report.docx](docs/report/Krait_Report.docx) | Final report in Word, with cover page and table of contents |
| [docs/report/front-end.md](docs/report/front-end.md) | Report: front-end sections |
| [docs/report/intermediate-code.md](docs/report/intermediate-code.md) | Report: intermediate code and optimization |
| [docs/report/machine-code.md](docs/report/machine-code.md) | Report: machine code |
