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
 Intermediate code        three-address code                      <- back end: Muaz
     |
     v
 Optimizer                smaller three-address code
     |
     v
 Code generation          x86 assembly, then gcc makes the .exe
```

The two halves meet at one place: the **checked syntax tree**. It is described in
`docs/AST.md`, and the back end starts from `src/backend/backend.c`. Neither
of us has to edit the other's folder.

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
| 11 | Machine code: x86 assembly generation | Muaz | Machine code 15% |
| 12 | Runtime library and linking to .exe | Muaz | (with #11) |
| 13 | Back-end tests against real Python | Muaz | |
| 14 | Report: back-end sections | Muaz | Report |
| 15 | Integration, final report and demo | Both | |

Group members: Yawar Kamal (2023763) and Muaz Nadeem (2023322). The front end
carries 35% of the marks plus the interface; the back end carries 40%.

Issues 1 to 7 are finished. [HANDOFF.md](HANDOFF.md) describes what is left for Muaz.

## Order of work

1. **M1 Front end** (issues 1 to 6). Nothing here waits for the back end.
2. **M2 Back end** (issues 8 to 13). Start with #8. #10 and #11 can then run in
   parallel, because both only read three-address code.
3. **M3 Report and demo** (issues 7, 14 and 15).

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
