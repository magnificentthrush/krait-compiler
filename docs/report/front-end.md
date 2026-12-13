# Krait: front-end report

CS424 Compiler Construction, term project. This part covers report items 1, 2,
3, 4 and 8, plus semantic analysis. Items 5 and 6 are in the report by
Muaz, and item 7 is in the report by Bilal.

All output below was produced by the compiler. The programs are in
[`samples`](samples).

## 1. Group members

| Name | Registration | Work |
|------|--------------|------|
| Yawar Kamal | 2023763 | Lexer, parser, semantic analysis, interface |
| Muaz Nadeem | 2023322 | Intermediate code, optimization |
| Muhammad Bilal | to be added | Machine code, runtime library, back-end tests |

## 2. Compiler name

**Krait**, after the snake found in Pakistan, because it compiles a Python-like
language. A Krait program is a normal Python program with types written on
function parameters, so it also runs under Python. The full language is in
[LANGUAGE.md](../LANGUAGE.md).

| Part | Tool |
|------|------|
| Lexer | Flex |
| Parser | Bison |
| Everything else | C, compiled with gcc |

## 3. Lexer

The lexer is a Flex scanner in `src/frontend/lexer.l`. Python has no braces, so
blocks come from indentation. At the start of each line the scanner compares the
indentation with a stack of open blocks:

- deeper than the top of the stack: push it and return `INDENT`
- shallower: pop until it matches, and return one `DEDENT` for each block closed
- inside brackets, or on a blank or comment line: ignored

### Example

```python
# Sum of even numbers
total = 0
for i in range(0x0A):
    if i % 2 == 0:
        total += i
print("total\t", total, 2.5e3)
```

```
> krait --tokens lexer.py
LINE:COL TOKEN      VALUE
2:1      NAME       total
2:7      OPERATOR   =
2:9      INT        0
2:10     NEWLINE    
3:1      KEYWORD    for
3:5      NAME       i
3:7      KEYWORD    in
3:10     NAME       range
3:15     DELIMITER  (
3:16     INT        0x0A
3:20     DELIMITER  )
3:21     DELIMITER  :
3:22     NEWLINE    
4:5      INDENT     
4:5      KEYWORD    if
4:8      NAME       i
4:10     OPERATOR   %
4:12     INT        2
4:14     OPERATOR   ==
4:17     INT        0
4:18     DELIMITER  :
4:19     NEWLINE    
5:9      INDENT     
5:9      NAME       total
5:15     OPERATOR   +=
5:18     NAME       i
5:19     NEWLINE    
6:1      DEDENT     
6:1      DEDENT     
6:1      NAME       print
6:6      DELIMITER  (
6:7      STRING     "total\t"
6:16     DELIMITER  ,
6:18     NAME       total
6:23     DELIMITER  ,
6:25     FLOAT      2.5e3
6:30     DELIMITER  )
6:31     NEWLINE    
38 tokens
```

The last two `DEDENT` tokens before `print` come from one line that closes two blocks.

### Lexical errors

The scanner reports an error and carries on, so one run finds them all.

```python
price = 12abc
name = "never closed
if price $ 3:
        x = 1
    y = 2
```

```
> krait --check lexer_errors.py
lexer_errors.py:1:9: error: invalid number '12abc'
    1 | price = 12abc
      |         ^
lexer_errors.py:2:8: error: string is never closed
    2 | name = "never closed
      |        ^
lexer_errors.py:3:10: error: unexpected character '$'
    3 | if price $ 3:
      |          ^
lexer_errors.py:5:5: error: unindent does not match any outer block
    5 |     y = 2
      |     ^
4 errors, 0 warnings
```

## 4. Parser

The parser is an LALR(1) grammar in `src/frontend/parser.y`, and Bison reports no
conflicts. Operator precedence comes from having one rule per level, from `or`
down to `**`, instead of precedence declarations.

### Example

```python
def power(base: int, n: int) -> int:
    result = 1
    while n > 0:
        result *= base
        n -= 1
    return result

print(-power(2, 3) + 4 * 5 ** 2)
```

```
> krait --ast parser.py
Program
|-- Function power(base: int, n: int) -> int
|   |-- Assign
|   |   |-- Name result
|   |   `-- Int 1
|   |-- While
|   |   |-- Compare >
|   |   |   |-- Name n
|   |   |   `-- Int 0
|   |   `-- Body
|   |       |-- Update *=
|   |       |   |-- Name result
|   |       |   `-- Name base
|   |       `-- Update -=
|   |           |-- Name n
|   |           `-- Int 1
|   `-- Return
|       `-- Name result
`-- Expression
    `-- Call
        |-- Name print
        `-- Binary +
            |-- Unary -
            |   `-- Call
            |       |-- Name power
            |       |-- Int 2
            |       `-- Int 3
            `-- Binary *
                |-- Int 4
                `-- Binary **
                    |-- Int 5
                    `-- Int 2
```

The last statement shows precedence: `**` is applied first, then `*`, then `+`,
and the minus sign applies to the result of the call.

### Syntax errors

After an error the parser skips to the end of the line and continues, so one run
finds them all. If that line should have opened a block, the block is still parsed.

```python
x = 1 +
def f(a: int) -> int
    return a * 2
if x == 1:
print("not indented")
for 5 in x:
    pass
```

```
> krait --ast parser_errors.py
parser_errors.py:1:8: error: syntax error, unexpected end of line
    1 | x = 1 +
      |        ^
parser_errors.py:2:21: error: syntax error, unexpected end of line, expecting ':' or '['
    2 | def f(a: int) -> int
      |                     ^
parser_errors.py:5:1: error: syntax error, unexpected name, expecting indent
    5 | print("not indented")
      | ^
parser_errors.py:6:5: error: syntax error, unexpected integer, expecting name
    6 | for 5 in x:
      |     ^
4 errors, 0 warnings
```

## 5. Semantic analysis

This phase runs in four steps:

1. Collect all functions, classes, methods and fields, so their order in the file does not matter.
2. Work out the type of each field that `__init__` creates.
3. Check the statements at the top level, which gives the global variables their types.
4. Check the body of every function.

### Symbol tables

```python
from dataclasses import dataclass

@dataclass
class Point:
    x: float
    y: float = 0.0

def shift(p: Point, by: int) -> float:
    moved = p.x + by
    return moved

p = Point(1.5)
if shift(p, 2):
    print(shift(p, 2))
```

```
> krait --symbols semantic.py
Global scope: 4 bytes of variables
  NAME           KIND      TYPE                   SIZE  OFFSET  LINE
  Point          class     struct                    -       -     4
  shift          function  (Point, int) -> float     -       -     8
  p              global    Point                     4       0    12

Struct Point: 16 bytes per object
  NAME           KIND      TYPE   SIZE  OFFSET  LINE
  x              field     float     8       0     5
  y              field     float     8       8     6

Function shift: 8 bytes of parameters, 8 bytes of locals
  NAME           KIND      TYPE   SIZE  OFFSET  LINE
  p              param     Point     4       0     8
  by             param     int       4       4     8
  moved          local     float     8       0     9
```

Each variable has a size and an offset, which the code generator uses directly.

### Checked tree

```
> krait --typed-ast semantic.py
Program
|-- Import dataclass from dataclasses
|-- Struct Point
|   |-- Assign : float
|   |   `-- Name x : float
|   `-- Assign : float
|       |-- Name y : float
|       `-- Float 0.0 : float
|-- Function shift(p: Point, by: int) -> float
|   |-- Assign
|   |   |-- Name moved : float
|   |   `-- Binary + : float
|   |       |-- Attribute .x : float
|   |       |   `-- Name p : Point
|   |       `-- Cast : float
|   |           `-- Name by : int
|   `-- Return
|       `-- Name moved : float
|-- Assign
|   |-- Name p : Point
|   `-- New Point : Point
|       |-- Float 1.5 : float
|       `-- Float 0.0 : float
`-- If
    |-- Cast : bool
    |   `-- Call shift : float
    |       |-- Name p : Point
    |       `-- Int 2 : int
    `-- Then
        `-- Expression
            `-- Call built-in print
                `-- Call shift : float
                    |-- Name p : Point
                    `-- Int 2 : int
```

Every expression now has a type. The compiler added three things that are not in
the source: the cast of `by` to `float`, the default value of `y` in
`Point(1.5)`, and the cast of the `if` condition to `bool`.

### Semantic errors

```python
def area(w: int, h: int) -> int:
    if w > 0:
        return w * h

size = area(3, "4")
size = 2.5
print("size is " + size)
print(total)
items = []
break
```

```
> krait --check semantic_errors.py
semantic_errors.py:1:5: error: 'area' can end without returning int
    1 | def area(w: int, h: int) -> int:
      |     ^
semantic_errors.py:5:16: error: argument 'h' of 'area' must be int, not str
    5 | size = area(3, "4")
      |                ^
semantic_errors.py:6:8: error: 'size' must be int, not float
    6 | size = 2.5
      |        ^
semantic_errors.py:7:18: error: cannot use '+' with str and int, convert with str() first
    7 | print("size is " + size)
      |                  ^
semantic_errors.py:8:7: error: 'total' is not defined
    8 | print(total)
      |       ^
semantic_errors.py:9:9: error: an empty list needs a type, for example 'x: list[int] = []'
    9 | items = []
      |         ^
semantic_errors.py:10:1: error: 'break' is only allowed in a loop
   10 | break
      | ^
7 errors, 0 warnings
```

## 6. Interface

### Desktop window

`python tools/krait_gui.py` opens an editor with one tab for each phase.

![The window showing the checked tree of a program](images/window.png)

Errors are listed at the bottom and their lines are marked. Clicking an error
moves the cursor to it.

![The window showing three errors](images/window_errors.png)

### Command line

```
> krait --help
usage: krait [options] file.py

Show a phase (more than one is allowed):
  --tokens      token table from the lexer
  --ast         syntax tree from the parser
  --symbols     symbol tables
  --typed-ast   syntax tree after type checking
  --tac         three-address code
  --tac-opt     three-address code after optimization
  --asm         x86 assembly
  --all         all of the above

Build:
  (no option)   compile file.py to file.exe
  -o FILE       choose the name of the .exe
  --run         compile, then run the program
  --check       only look for errors
  --no-opt      do not optimize the three-address code

  --help, --version

Exit code: 0 success, 1 errors in the program, 2 wrong usage.
```

## 7. Testing

`mingw32-make test` runs the test suite. Each phase has programs that must be
accepted and programs that must be rejected, with the expected output saved next
to them. Every accepted semantic test and example is also run with real Python,
to confirm that it is valid Python.

These checks were made during development:

| Check | Result |
|-------|--------|
| Tokens compared with Python's `tokenize` on standard library files | Same, apart from syntax Krait leaves out |
| 3000 random expressions compared with Python's `ast` module | All trees the same |
| More than 8000 programs with random changes | No crash, and no accepted program failed in Python with a syntax or type error |

Some of those accepted programs did stop in Python with errors that depend on
run time, such as an index out of range, a field of `None`, or a function that
reads a global before the file assigns it. The runtime library has to handle these.
