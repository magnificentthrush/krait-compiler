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

## Documents

| File | Content |
|------|---------|
| [docs/PLAN.md](docs/PLAN.md) | Architecture, work split, order of work |
| [docs/LANGUAGE.md](docs/LANGUAGE.md) | The language Krait accepts |
