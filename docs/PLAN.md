# Project plan

**Krait** compiles a statically typed subset of Python to 32-bit x86 machine code.
It is written in C with Flex and Bison.

## Pipeline

```
 program.py
     |
     v
 Lexer  (Flex)            tokens, INDENT / DEDENT
     |
     v
 Parser (Bison)           syntax tree
     |
     v
 Semantic analysis        symbol tables, types, checked tree      <- front end: Yawar
 ------------------------------------------------------------------------------------
 Intermediate code        three-address code
     |
     v
 Optimizer                smaller three-address code              <- back end: Muaz
 ------------------------------------------------------------------------------------
 Code generation          x86 assembly, then gcc makes the .exe   <- back end: Bilal
```

The parts meet at two places:

- **Yawar to Muaz:** the checked syntax tree, described in `docs/AST.md`. The back end
  starts from `src/backend/backend.c`.
- **Muaz to Bilal:** the three-address code. Both agree on its format first, and Muaz
  pushes it as `src/backend/tac.h`.

## Work split

| # | Issue | Owner | Rubric |
|---|-------|-------|--------|
| 1 | Project setup: build, layout and diagnostics | Yawar | |
| 2 | Lexer: tokens, indentation and lexical errors | Yawar | Lexical 5% |
| 3 | Parser: Bison grammar and syntax tree | Yawar | Syntax 15% |
| 4 | Semantic analysis: types, scopes and symbol tables | Yawar | Semantic 15% |
| 5 | Semantic analysis: type checking and control-flow checks | Yawar | (with #4) |
| 6 | Interface: command line and desktop window | Yawar | Interface |
| 7 | Report: front-end sections | Yawar | Report |
| 8 | Intermediate code: expressions and control flow | Muaz | Intermediate 15% |
| 9 | Intermediate code: functions, lists and classes | Muaz | (with #8) |
| 10 | Code optimization | Muaz | Optimization 10% |
| 11 | Machine code: x86 assembly generation | Bilal | Machine code 15% |
| 12 | Runtime library and linking to .exe | Bilal | (with #11) |
| 13 | Back-end tests against real Python | Bilal | |
| 14 | Report: intermediate code and optimization sections | Muaz | Report |
| 15 | Integration, final report and demo | Everyone | |
| 16 | Report: machine code section | Bilal | Report |

| Member | Registration | Marks for the code |
|--------|--------------|--------------------|
| Yawar Kamal | 2023763 | 35%, plus the interface |
| Muaz Nadeem | 2023322 | 25% |
| Muhammad Bilal | to be added | 15%, plus the runtime library and the tests |

Issues 1 to 7 are finished. [HANDOFF.md](HANDOFF.md) describes what is left for Muaz and Bilal.

## Order of work

1. **M1 Front end** (issues 1 to 6). Nothing here waits for the back end.
2. **M2 Back end** (issues 8 to 13). Muaz and Bilal agree on `tac.h` first. Then Muaz does
   #8, #9 and #10 while Bilal does #12, #11 and #13.
3. **M3 Report and demo** (issues 7, 14, 15 and 16).

## Design decisions

| Decision | Reason |
|----------|--------|
| Source is a subset of Python 3 with type hints | Types are known at compile time, so we can generate real machine code instead of an interpreter |
| Every Krait program is a valid Python program | Real Python tells us the right output for every test |
| C with Flex and Bison | The project asks for compiler construction tools, and we know them from the labs |
| Target is 32-bit x86, AT&T syntax | It is what the MinGW gcc from the labs assembles and links |
| Semantic phase inserts all type conversions | The back end never has to decide how to mix `int` and `float` |

## Working together

- One branch per issue, for example `issue-8-tac`, merged to `main` when its tests pass.
- Put `Closes #8` in the commit or pull request so the issue closes itself.
- Run `mingw32-make test` before merging.
- If the checked tree has to change, agree on it first and update `docs/AST.md` in the same commit.
