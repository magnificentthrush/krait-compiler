# Krait: Final Report

CS424 Compiler Construction, term project. Course instructor: Waheed Ahmed.

This is the final report. It merges the three parts that each member wrote:
`front-end.md` (Yawar), `intermediate-code.md` (Muaz) and `machine-code.md`
(Bilal). The Word version, with the cover page and a table of contents, is
`Krait_Report.docx`, made from this file by `tools/make_report_docx.js`.

All compiler output in this report was produced by the compiler itself. The
programs are in [`samples`](samples).

## 1. Introduction

### 1.1 Group members

*Table 1: Group members and their work*

| Name | Registration | Work |
|------|--------------|------|
| Yawar Kamal | 2023763 | Lexer, parser, semantic analysis, interface |
| Muaz Nadeem | 2023322 | Intermediate code, optimization |
| Muhammad Bilal | 2023394 | Machine code, runtime library, back-end tests |

### 1.2 Compiler name

The compiler is called **Krait**, after the snake found in Pakistan, because it
compiles a Python-like language. A Krait program is a normal Python program
with types written on function parameters, so it also runs under Python. This
lets real Python decide the correct output for every test (Section 10).

### 1.3 The source language

Krait is a subset of Python 3. The difference is that Krait knows the type of
everything before the program runs, so types must be written on function
parameters and are worked out everywhere else. Table 2 lists the types and
Table 3 the statements. The full language is in [LANGUAGE.md](../LANGUAGE.md).

*Table 2: Types of the Krait language*

| Type | Size | Notes |
|------|------|-------|
| `int` | 4 bytes | 32-bit signed |
| `float` | 8 bytes | double precision |
| `bool` | 4 bytes | `True` or `False` |
| `str` | 4 bytes | reference, cannot be changed |
| `list[T]` | 4 bytes | reference to an array that can grow |
| class name | 4 bytes | reference to an object, may be `None` |

*Table 3: Statements of the Krait language*

| Statement | Form |
|-----------|------|
| Assignment | `x = 1`, `x: float = 1`, `p.x = 1`, `a[i] = 1` |
| Update | `+=` `-=` `*=` `/=` `//=` `%=` `**=` |
| Branch | `if` / `elif` / `else` |
| Loop | `while`, `for x in range(...)`, `for x in some_list`, `break`, `continue` |
| Function | `def name(a: int, b: str) -> int:` |
| Class | `class Name:` with `__init__`, methods and fields |
| Struct | `@dataclass` before a class with typed fields |
| Other | `return`, `pass`, `global` |

The built-in functions are `print` (with `sep=` and `end=`), `input`, `len`,
`range`, `int`, `float`, `str`, `bool`, `abs`, `min` and `max`. Lists have
`append(x)` and `pop()`. Exceptions, inheritance, lambdas, nested functions,
tuples, dictionaries, slices, comprehensions and f-strings are not supported,
and Krait reports an error for each of them.

### 1.4 Structure of the compiler

Krait translates a Krait program into a 32-bit Windows `.exe`. Figure 1 shows
the phases and who wrote each one. Table 4 lists the tools.

*Figure 1: Phases of the compiler*

```
 source.py
    |
    v
 Lexer (Flex)                 tokens              Yawar   Section 2
 Parser (Bison)               syntax tree         Yawar   Section 3
 Semantic analysis            checked tree        Yawar   Section 4
    |
    v
 Intermediate code            three-address code  Muaz    Section 5
 Optimizer                    three-address code  Muaz    Section 6
    |
    v
 x86 code generator           assembly (.s)       Bilal   Section 7
 gcc + runtime library        program.exe         Bilal   Section 8
```

*Table 4: Tools used*

| Part | Tool |
|------|------|
| Lexer | Flex |
| Parser | Bison |
| Everything else | C, compiled with gcc |
| Assembling and linking | gcc (MinGW, 32-bit) |

The front end hands the back end a checked tree in which every expression has a
type and every conversion is an explicit cast (see [AST.md](../AST.md)). The two
back-end parts share the three-address code format in `src/backend/tac.h`.

*Table 5: Main design decisions*

| Decision | Reason |
|----------|--------|
| Source is a subset of Python 3 with type hints | Types are known at compile time, so the compiler generates real machine code instead of an interpreter |
| Every Krait program is a valid Python program | Real Python gives the right output for every test |
| C with Flex and Bison | The project asks for compiler construction tools, and we know them from the labs |
| Target is 32-bit x86, AT&T syntax | It is what the MinGW gcc from the labs assembles and links |
| Semantic phase inserts all type conversions | The back end never has to decide how to mix `int` and `float` |

## 2. Lexical analysis

The lexer is a Flex scanner in `src/frontend/lexer.l`. Python has no braces, so
blocks come from indentation. At the start of each line the scanner compares the
indentation with a stack of open blocks:

- deeper than the top of the stack: push it and return `INDENT`
- shallower: pop until it matches, and return one `DEDENT` for each block closed
- inside brackets, or on a blank or comment line: ignored

### 2.1 Example

Listing 1 is a small program, and Listing 2 the tokens the lexer produces for it.

*Listing 1: lexer.py*

```python
# Sum of even numbers
total = 0
for i in range(0x0A):
    if i % 2 == 0:
        total += i
print("total\t", total, 2.5e3)
```

*Listing 2: Token table for Listing 1*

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

The two `DEDENT` tokens before `print` come from one line that closes two blocks.

### 2.2 Lexical errors

The scanner reports an error and carries on, so one run finds them all
(Listings 3 and 4).

*Listing 3: lexer_errors.py*

```python
price = 12abc
name = "never closed
if price $ 3:
        x = 1
    y = 2
```

*Listing 4: Lexical errors reported for Listing 3*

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

## 3. Syntax analysis

The parser is an LALR(1) grammar in `src/frontend/parser.y`, and Bison reports no
conflicts. Operator precedence comes from having one rule per level, from `or`
down to `**`, instead of precedence declarations.

### 3.1 Example

*Listing 5: parser.py*

```python
def power(base: int, n: int) -> int:
    result = 1
    while n > 0:
        result *= base
        n -= 1
    return result

print(-power(2, 3) + 4 * 5 ** 2)
```

*Listing 6: Syntax tree for Listing 5*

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

The last statement in Listing 6 shows precedence: `**` is applied first, then
`*`, then `+`, and the minus sign applies to the result of the call.

### 3.2 Syntax errors

After an error the parser skips to the end of the line and continues, so one run
finds them all. If that line should have opened a block, the block is still
parsed (Listings 7 and 8).

*Listing 7: parser_errors.py*

```python
x = 1 +
def f(a: int) -> int
    return a * 2
if x == 1:
print("not indented")
for 5 in x:
    pass
```

*Listing 8: Syntax errors reported for Listing 7*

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

## 4. Semantic analysis

This phase runs in four steps:

1. Collect all functions, classes, methods and fields, so their order in the file does not matter.
2. Work out the type of each field that `__init__` creates.
3. Check the statements at the top level, which gives the global variables their types.
4. Check the body of every function.

### 4.1 Symbol tables

Listing 9 is the program used in this section, and Listing 10 its symbol tables.

*Listing 9: semantic.py*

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

*Listing 10: Symbol tables for Listing 9*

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

Each variable has a size and an offset, which the intermediate code (Section 5)
and the x86 code generator (Section 7.1) use directly.

### 4.2 Checked tree

*Listing 11: Checked tree for Listing 9*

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

### 4.3 Semantic errors

*Listing 12: semantic_errors.py*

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

*Listing 13: Semantic errors reported for Listing 12*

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

## 5. Intermediate code generation

The generator in `src/backend/tac_gen.c` turns the checked tree (Section 4.2)
into three-address code. The optimizer (Section 6) reads that code and writes
better code in the same format, so the x86 code generator (Section 7) works with
or without it.

### 5.1 Format

Each instruction is a quadruple: an operation, up to two arguments and a result.
Table 6 lists the instructions.

*Table 6: Three-address code instructions*

| Instruction | Meaning |
|-------------|---------|
| `x = a` | copy |
| `x = a op b` | `+ - * / // % **` and `== != < <= > >=` |
| `x = -a`, `x = not a` | negation |
| `x = (float) a`, `x = (int) a` | int to float, float to int |
| `x = *(a + 8)`, `*(a + 8) = b` | read or write memory, for fields and list elements |
| `check a` | stop with an error if `a` is `None` |
| `L1:`, `goto L1` | label and jump |
| `if a goto L1`, `ifFalse a goto L1` | conditional jump |
| `param a`, `x = call f, n` | call with `n` arguments |
| `return a` | return, with or without a value |

Operands are temps (`t1`, `t2`, numbered per function), variables (the symbols
from the symbol table, with their size and offset), constants and `None`. Every
operand has one of three classes (Table 7), which decides how much space it
needs on 32-bit x86.

*Table 7: Operand classes*

| Class | Bytes | Holds |
|-------|-------|-------|
| int | 4 | `int` and `bool` |
| float | 8 | `float` |
| reference | 4 | `str`, `list` and objects; `None` is 0 |

Strings, lists, input and object memory are handled by the runtime library
(Section 8.1), which the code calls by name: `krait_print_int`,
`krait_str_concat`, `krait_list_at` and so on. `tac.h` lists all of them with
their arguments.

### 5.2 Translation of each construct

*Table 8: How each construct is translated*

| Construct | Code |
|-----------|------|
| `a and b`, `a or b`, `not a` in a condition | jumps only: the right side runs only when the left side does not decide |
| `if` / `elif` / `else` | `ifFalse cond goto else`, the branch, `goto end` |
| `while` | a label at the top, the test, the body, `goto top` |
| `for i in range(a, b, c)` | a hidden counter in a temp; `b` and `c` are evaluated once; `i` gets the counter at the start of each round |
| `for x in items` | a hidden index; the length is read again every round, so items appended in the loop are visited |
| `break`, `continue` | `goto` to the end or to the step of the innermost loop |
| `s + t`, `s < t` on strings | `krait_str_concat`, or `krait_str_compare` and a comparison with 0 |
| `items[i]` | `t = call krait_list_at, 2` gives the address, then `x = *(t + 0)` |
| `p.x` | `check p`, then `x = *(p + offset)` with the field's offset |
| `Cls(args)` | `krait_new` with the object size, the field defaults, then `Cls.__init__` with the object as first argument |
| `obj.method(args)` | `check obj`, then the object as first `param` |
| `print(a, b)` | all arguments first, then one print call per value with `sep` between and `end` after |
| `min`, `max`, `abs` | a copy, a comparison and a jump, no call |

Python decides the order of evaluation, and the code keeps it. A global variable
read before a call is copied into a temp first, because the call may change it,
and `x[i] += f()` evaluates `x` and `i` only once.

### 5.3 Example

*Listing 14: tac.py*

```python
class Account:
    def __init__(self, owner: str):
        self.owner = owner
        self.balance = 0.0

    def deposit(self, amount: float) -> None:
        self.balance += amount


def count_odd(values: list[int]) -> int:
    count = 0
    for v in values:
        if v % 2 != 0 and v > 0:
            count += 1
    return count


a = Account("Muaz")
for i in range(3):
    a.deposit(i * 1.5)
print(a.owner, a.balance, count_odd([3, -5, 8, 9]))
```

*Listing 15: Three-address code for Listing 14*

```
> krait --tac tac.py
global a: Account  (offset 0, 4 bytes)
global i: int  (offset 4, 4 bytes)

function Account.__init__(self: Account, owner: str)
    check self
    *(self + 0) = owner         # Account.owner
    check self
    *(self + 4) = 0.0           # Account.balance
    return

function Account.deposit(self: Account, amount: float)
    check self
    t1 = *(self + 4)            # Account.balance
    t2 = t1 + amount
    *(self + 4) = t2            # Account.balance
    return

function count_odd(values: list[int]) -> int
    local count: int  (offset 0, 4 bytes)
    local v: int  (offset 4, 4 bytes)
    count = 0
    t1 = values
    t2 = 0
L1:
    param t1
    t3 = call krait_list_len, 1
    t4 = t2 < t3
    ifFalse t4 goto L3
    param t1
    param t2
    t5 = call krait_list_at, 2
    v = *(t5 + 0)
    t6 = v % 2
    t7 = t6 != 0
    ifFalse t7 goto L4
    t8 = v > 0
    ifFalse t8 goto L4
    count = count + 1
L4:
L2:
    t2 = t2 + 1
    goto L1
L3:
    return count

function <main>()
    param 12
    t1 = call krait_new, 1
    param t1
    param "Muaz"
    call Account.__init__, 2
    a = t1
    t2 = 0
L5:
    t3 = t2 < 3
    ifFalse t3 goto L7
    i = t2
    check a
    t4 = (float) i
    t5 = t4 * 1.5
    param a
    param t5
    call Account.deposit, 2
L6:
    t2 = t2 + 1
    goto L5
L7:
    check a
    t6 = *(a + 0)               # Account.owner
    check a
    t7 = *(a + 4)               # Account.balance
    param 4
    t8 = call krait_list_new, 1
    param t8
    t9 = call krait_list_push, 1
    *(t9 + 0) = 3
    param t8
    t10 = call krait_list_push, 1
    *(t10 + 0) = -5
    param t8
    t11 = call krait_list_push, 1
    *(t11 + 0) = 8
    param t8
    t12 = call krait_list_push, 1
    *(t12 + 0) = 9
    param t8
    t13 = call count_odd, 1
    param t6
    call krait_print_str, 1
    param " "
    call krait_print_str, 1
    param t7
    call krait_print_float, 1
    param " "
    call krait_print_str, 1
    param t13
    call krait_print_int, 1
    param "\n"
    call krait_print_str, 1
    return
```

Points to note in Listing 15:

- Globals and locals are listed with the offsets from the symbol table (Section 4.1).
- `a.owner` reads offset 0 and `a.balance` offset 4: the field offsets of `Account`.
- `v % 2 != 0 and v > 0` became two `ifFalse` jumps to `L4`, so `v > 0` is not evaluated when `v` is even.
- `i * 1.5` became `(float) i` first: the cast the front end inserted.
- The list `[3, -5, 8, 9]` is built with one `krait_list_push` and one store per element.
- The loop over `values` copies the list into `t1` first, as Python iterates the list itself, even if the variable changes.

## 6. Code optimization

The optimizer is in `src/backend/optimize.c`. It splits each function into basic
blocks: a block starts at a label or after a jump, and ends at a jump or a
return. Table 9 lists the optimizations.

### 6.1 Optimizations

*Table 9: Optimizations*

| Optimization | Where | Example |
|--------------|-------|---------|
| Constant folding | block | `t = 4 * 8` becomes `t = 32` |
| Constant propagation | block | after `scale = 2`, `t * scale` becomes `t * 2` |
| Copy propagation | block | after `y = x`, a use of `y` becomes `x` |
| Common subexpression elimination | block | the second `w * h` reuses the first; also a second load of the same field |
| Algebraic simplification | block | `x * 1`, `x + 0`, `x ** 1` become `x`; `x * 2` becomes `x + x`; `x ** 2` becomes `x * x` |
| Repeated checks | block | a second `check p` for the same `p` is dropped |
| Unreachable code | function | blocks that no path from the start reaches |
| Jump cleanup | function | jumps to the next line, jumps to jumps, unused labels |
| Dead code | function | assignments to temps and locals that are never read, from liveness analysis |

The passes repeat until nothing changes, because one creates work for the next:
propagating `scale = 2` makes `scale > 5` a constant, folding makes the `if`
always false, and its body becomes unreachable.

Folding follows Python, not C. `-7 // 2` folds to `-4` and `-7 % 3` to `2`,
because Python rounds toward negative infinity. A division by zero is never
folded, so it still stops the program at run time. For `float` only exact rules
are used: `x + 0.0` is kept, because it is not `x` when `x` is `-0.0`, and
`x * 0.0` is kept because of infinities and NaN.

A call can change any global variable and any object, so at each call the
optimizer forgets what it knew about globals and memory. Locals and temps are
not affected.

### 6.2 Example

Listing 16 is the program, Listing 17 its code before optimization and
Listing 18 after.

*Listing 16: optimize.py*

```python
def area(w: int, h: int) -> int:
    scale = 2
    unused = w * 100
    result = (w * h) * scale + (w * h) * 1 + 0
    if scale > 5:
        print("never")
    return result ** 1


size = 4 * 8 - 2
print(area(size, 3), -7 // 2, size % 7)
```

*Listing 17: Three-address code for Listing 16, before optimization*

```
> krait --tac optimize.py
global size: int  (offset 0, 4 bytes)

function area(w: int, h: int) -> int
    local scale: int  (offset 0, 4 bytes)
    local unused: int  (offset 4, 4 bytes)
    local result: int  (offset 8, 4 bytes)
    scale = 2
    unused = w * 100
    t1 = w * h
    t2 = t1 * scale
    t3 = w * h
    t4 = t3 * 1
    t5 = t2 + t4
    result = t5 + 0
    t6 = scale > 5
    ifFalse t6 goto L1
    param "never"
    call krait_print_str, 1
    param "\n"
    call krait_print_str, 1
L1:
    t7 = result ** 1
    return t7

function <main>()
    t1 = 4 * 8
    size = t1 - 2
    param size
    param 3
    t2 = call area, 2
    t3 = -7 // 2
    t4 = size % 7
    param t2
    call krait_print_int, 1
    param " "
    call krait_print_str, 1
    param t3
    call krait_print_int, 1
    param " "
    call krait_print_str, 1
    param t4
    call krait_print_int, 1
    param "\n"
    call krait_print_str, 1
    return
```

*Listing 18: Three-address code for Listing 16, after optimization*

```
> krait --tac-opt optimize.py
# 36 instructions before optimization, 22 after

global size: int  (offset 0, 4 bytes)

function area(w: int, h: int) -> int
    local scale: int  (offset 0, 4 bytes)
    local unused: int  (offset 4, 4 bytes)
    local result: int  (offset 8, 4 bytes)
    t1 = w * h
    t2 = t1 + t1
    t3 = t2 + t1
    return t3

function <main>()
    size = 30
    param 30
    param 3
    t1 = call area, 2
    t2 = size % 7
    param t1
    call krait_print_int, 1
    param " "
    call krait_print_str, 1
    param -4
    call krait_print_int, 1
    param " "
    call krait_print_str, 1
    param t2
    call krait_print_int, 1
    param "\n"
    call krait_print_str, 1
    return
```

Table 10 explains what happened in `area`.

*Table 10: Changes the optimizer made to area*

| Before | After | Why |
|--------|-------|-----|
| `scale = 2`, `t2 = t1 * scale` | `t2 = t1 + t1` | constant propagation, then `x * 2` is `x + x` |
| `t3 = w * h` | gone | common subexpression: same as `t1` |
| `t4 = t3 * 1`, `result = t5 + 0` | gone | algebraic simplification |
| `unused = w * 100` | gone | dead code: never read |
| `t6 = scale > 5` and the `print` | gone | folded to false, then unreachable |
| `t7 = result ** 1` | `return t3` | algebraic simplification and copy propagation |

In the top-level code, `4 * 8 - 2` became `30` and `-7 // 2` became `-4`.
`size % 7` was not folded: it comes after the call to `area`, which could have
changed the global `size`. The option `--no-opt` turns the optimizer off, which
the tests use to compare the output with and without it (Section 10).

## 7. Machine code generation

The x86 generator in `src/backend/x86_gen.c` turns three-address code
(Section 5) into 32-bit x86 assembly in AT&T syntax. It reads the format in
`src/backend/tac.h`, so it works the same with or without the optimizer.
Table 11 lists the back-end files.

*Table 11: Files of the machine code part*

| File | What it does |
|------|--------------|
| `src/backend/x86_gen.c` | Three-address code to 32-bit x86 assembly, AT&T syntax |
| `src/backend/x86_link.c` | Calls gcc to assemble the code and link it with the runtime library, and runs the program |
| `runtime/krait_runtime.c` | The runtime library: printing, input, strings, lists, objects, errors, Python arithmetic |

### 7.1 Storage

Every function gets a normal stack frame (Figure 2). The symbol table
(Section 4.1) already gives each variable its size and offset, so the generator
only adds a base (Table 12).

*Table 12: Where each kind of value is stored*

| What | Where | Example |
|------|-------|---------|
| Global variables | one block, `krait_globals`, in `.bss`, so they start at zero | `krait_globals+4` |
| Parameters | above `%ebp`, pushed by the caller | `8(%ebp)` is the first |
| Local variables | below `%ebp`, set to zero by the prologue | `-8(%ebp)` |
| Temporaries | below the locals, 4 or 8 bytes each | `-12(%ebp)` |
| Strings and floats | constants in `.rdata` | `.LS0`, `.LF1` |

*Figure 2: Stack frame of a function*

```
        | argument 2    |  12(%ebp)
        | argument 1    |   8(%ebp)
        | return address|   4(%ebp)
%ebp -> | saved %ebp    |   0(%ebp)
        | locals        |  -4(%ebp) ...
        | temporaries   |
%esp -> |               |
```

### 7.2 Calling convention

Calls use cdecl, the convention of the C compiler, so the program's functions
and the runtime library call each other the same way:

- The `param` instructions before a `call` are pushed last first. A `float` takes 8 bytes, everything else 4.
- The caller removes the arguments after the call (`addl $12, %esp`).
- An `int`, `bool` or reference comes back in `%eax`, a `float` in `%st(0)`.
- C names get a `_` on Windows (`_krait_print_int`). Functions of the program are named `K.name` and methods `K.Class.method`, so they cannot clash with C names.
- `<main>`, the top-level code, becomes the C `main` function. Returning from it ends the program with exit code 0.

### 7.3 Instruction selection

*Table 13: x86 code for each three-address instruction*

| Three-address code | x86 |
|--------------------|-----|
| `x = a + b` (int) | `movl a, %eax` / `addl b, %eax` / `movl %eax, x` (also `subl`, `imull`) |
| `x = a < b` (int) | `cmpl b, %eax` / `setl %al` / `movzbl %al, %eax` |
| `x = a + b` (float) | `movsd a, %xmm0` / `addsd b, %xmm0` / `movsd %xmm0, x` (SSE2) |
| `x = a < b` (float) | `ucomisd` and `seta`, which are false when a value is NaN, as in Python |
| `x = -a` (float) | `fldl a` / `fchs` / `fstpl x`, which keeps `-0.0` correct |
| `x = (float) a`, `x = (int) a` | `cvtsi2sd`, `cvttsd2si` (rounds toward zero, like `int()`) |
| `x = a // b`, `a % b`, `a ** b` | a call to the runtime library, which follows Python's rules |
| `x = *(a + 8)`, `*(a + 8) = b` | `movl a, %ecx` / `movl 8(%ecx), %eax` |
| `check a` | `cmpl $0, a` / `jne` past a call of `krait_none_error` |
| `ifFalse t goto L` | `testl %eax, %eax` / `je .L` |
| `return a` | value into `%eax` or `%st(0)` / `leave` / `ret` |

### 7.4 Register use

Two rules keep the code shorter than one load and one store for each
instruction:

- **`%eax` remembers its value.** The generator knows which temp or variable `%eax` holds, so it does not load it again. A temp that is read only later in the same basic block stays in `%eax` and is never written to the stack. It is saved only when something else needs `%eax` first, such as a call. To decide this, the generator counts the reads of every temp before it starts.
- **A compare followed by a jump becomes one `cmpl` and one jump.** For `t1 = n > 0` followed by `ifFalse t1 goto L2`, with no other reads of `t1`, the code is `cmpl $0, %eax` then `jle .L2`, without making `t1` at all.

### 7.5 Example

Listing 19 is the program. Listing 20 is the optimized three-address code of
`power`, and Listings 21 to 24 are the x86 code.

*Listing 19: machine.py*

```python
def power(base: float, n: int) -> float:
    result = 1.0
    while n > 0:
        result = result * base
        n -= 1
    return result


def total(values: list[int]) -> int:
    s = 0
    for v in values:
        s += v
    return s


print(power(1.5, 3), total([4, -7, 10]), -7 // 2)
```

*Listing 20: Optimized three-address code of power*

```
function power(base: float, n: int) -> float
    local result: float  (offset 0, 8 bytes)
    result = 1.0
L1:
    t1 = n > 0
    ifFalse t1 goto L2
    result = result * base
    n = n - 1
    goto L1
L2:
    return result
```

In Listing 21, `result` is a local `float` at `-8(%ebp)`, `base` is the first
parameter at `8(%ebp)` (8 bytes), and `n` follows it at `16(%ebp)`. The test
`n > 0` is a single `cmpl` and `jle`, as described in Section 7.4.

*Listing 21: x86 code of power*

```
# power
K.power:
    pushl %ebp
    movl %esp, %ebp
    subl $16, %esp
    movl $0, -8(%ebp)
    movl $0, -4(%ebp)
    movsd .LF0+0, %xmm0
    movsd %xmm0, -8(%ebp)
.L1:
    movl 16(%ebp), %eax
    cmpl $0, %eax
    jle .L2
    movsd -8(%ebp), %xmm0
    mulsd 8(%ebp), %xmm0
    movsd %xmm0, -8(%ebp)
    movl 16(%ebp), %eax
    subl $1, %eax
    movl %eax, 16(%ebp)
    jmp .L1
.L2:
    fldl -8(%ebp)
    leave
    ret
```

`total` loops over a list with the runtime library (Listing 22). The list is the
first argument at `8(%ebp)`; the hidden loop counter is a temp at `-16(%ebp)`.

*Listing 22: x86 code of total*

```
# total
K.total:
    pushl %ebp
    movl %esp, %ebp
    subl $32, %esp
    movl $0, -8(%ebp)
    movl $0, -4(%ebp)
    movl $0, -8(%ebp)
    movl 8(%ebp), %eax
    movl %eax, -12(%ebp)
    movl $0, -16(%ebp)
.L3:
    pushl -12(%ebp)
    call _krait_list_len
    addl $4, %esp
    movl %eax, -20(%ebp)
    movl -16(%ebp), %eax
    cmpl -20(%ebp), %eax
    jge .L5
    pushl -16(%ebp)
    pushl -12(%ebp)
    call _krait_list_at
    addl $8, %esp
    movl %eax, %ecx
    movl 0(%ecx), %eax
    movl %eax, -4(%ebp)
    movl -8(%ebp), %eax
    addl -4(%ebp), %eax
    movl %eax, -8(%ebp)
    movl -16(%ebp), %eax
    addl $1, %eax
    movl %eax, -16(%ebp)
    jmp .L3
.L5:
    movl -8(%ebp), %eax
    leave
    ret
```

The top-level code is `_main` (Listing 23). `power(1.5, 3)` pushes the int, then
the two halves of the float constant, and saves the `float` result from
`%st(0)`. The list `[4, -7, 10]` is built with `krait_list_new` and
`krait_list_push`. The optimizer has already folded `-7 // 2` to `-4`.

*Listing 23: x86 code of the top-level code*

```
# <main>
    .globl _main
_main:
    pushl %ebp
    movl %esp, %ebp
    subl $32, %esp
    call ___main
    pushl $3
    pushl .LF1+4
    pushl .LF1+0
    call K.power
    addl $12, %esp
    fstpl -8(%ebp)
    pushl $4
    call _krait_list_new
    addl $4, %esp
    pushl %eax
    movl %eax, -12(%ebp)
    call _krait_list_push
    addl $4, %esp
    movl %eax, %ecx
    movl $4, 0(%ecx)
    pushl -12(%ebp)
    call _krait_list_push
    addl $4, %esp
    movl %eax, %ecx
    movl $-7, 0(%ecx)
    pushl -12(%ebp)
    call _krait_list_push
    addl $4, %esp
    movl %eax, %ecx
    movl $10, 0(%ecx)
    pushl -12(%ebp)
    call K.total
    addl $4, %esp
    pushl -4(%ebp)
    pushl -8(%ebp)
    movl %eax, -28(%ebp)
    call _krait_print_float
    addl $8, %esp
    pushl $.LS0
    call _krait_print_str
    addl $4, %esp
    pushl -28(%ebp)
    call _krait_print_int
    addl $4, %esp
    pushl $.LS0
    call _krait_print_str
    addl $4, %esp
    pushl $-4
    call _krait_print_int
    addl $4, %esp
    pushl $.LS1
    call _krait_print_str
    addl $4, %esp
    xorl %eax, %eax
    leave
    ret
```

*Listing 24: Global storage and constants, at the end of the file*

```
# global variables, all zero at the start
    .lcomm krait_globals, 4

# constants
    .section .rdata,"dr"
.LS0:
    .ascii " \0"
.LS1:
    .ascii "\012\0"
    .align 8
.LF0:
    .long 0, 1072693248            # 1
.LF1:
    .long 0, 1073217536            # 1.5
```

## 8. Runtime library and linking

### 8.1 The runtime library

`runtime/krait_runtime.c` is plain C, built once by the Makefile into
`build/krait_runtime.o` and linked into every program. Table 14 lists its
functions.

*Table 14: Functions of the runtime library*

| Function | Does |
|----------|------|
| `krait_print_int`, `_bool`, `_float`, `_str` | print like Python: `True`, `3.0`, `0.1`, `1e+16` |
| `krait_input` | read one line |
| `krait_str_concat`, `_compare`, `_len`, `_index` | strings, with negative indexes |
| `krait_str_from_int`, `_bool`, `_float`, `krait_int_from_str`, `krait_float_from_str` | `str()`, `int()` and `float()` |
| `krait_list_new`, `_len`, `_at`, `_push`, `_pop`, `_repeat` | growable lists, with bounds checks and negative indexes |
| `krait_new` | memory for an object, set to zero |
| `krait_int_floordiv`, `_mod`, `_pow`, `krait_float_div`, `_floordiv`, `_mod`, `_pow` | arithmetic that rounds toward negative infinity, and stops on division by zero |

A `float` is printed with the fewest digits that read back as the same number,
the way Python's `repr()` does. The library was compared with Python on 7,017
values, with no differences.

A runtime error prints one line and stops with exit code 1, as Python does
(Listing 25).

*Listing 25: A runtime error*

```
> krait --run tests/x86/error_index.py
1
error: list index out of range
```

### 8.2 Linking and running

`krait program.py` writes the assembly to a temporary `.s` file and runs:

```
gcc -o program.exe program.exe.s build/krait_runtime.o -lm
```

The environment variables `KRAIT_CC` and `KRAIT_RUNTIME` choose another C
compiler or runtime library. Listing 26 runs the example of Section 7.5 next to
real Python.

*Listing 26: The example compiled and run, next to Python*

```
> krait --run docs/report/samples/machine.py
3.375 7 -4

> python docs/report/samples/machine.py
3.375 7 -4
```

## 9. Interface

### 9.1 Desktop window

`python tools/krait_gui.py` opens an editor with one tab for each phase
(Figure 3).

![Figure 3: The window showing the checked tree of a program](images/window.png)

Errors are listed at the bottom and their lines are marked. Clicking an error
moves the cursor to it (Figure 4).

![Figure 4: The window showing three errors](images/window_errors.png)

### 9.2 Command line

Listing 27 shows every option. Each phase of Sections 2 to 7 can be shown on its
own.

*Listing 27: Options of the command line*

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

## 10. Testing

`mingw32-make test` runs the whole test suite (Table 15). Each phase has
programs that must be accepted and programs that must be rejected, with the
expected output saved next to them. Every example and test program is compiled
to an `.exe` with and without the optimizer, run, and compared with real Python:
both what it prints and its exit code.

*Table 15: The test suite*

| Folder | Check |
|--------|-------|
| `tests/lexer`, `tests/parser`, `tests/symbols`, `tests/semantic` | tokens, trees, symbol tables and errors are the same as the saved output |
| `tests/tac` | the code for small programs is the same as the saved code |
| `tests/opt` | one program per optimization, with the code before and after |
| `tests/x86` | floats, integers, strings, input, objects and runtime errors; `NAME.py` reads its input from `NAME.txt` |
| all programs | the `.exe` prints the same and exits the same as Python, with and without the optimizer |

*Listing 28: Result of the test suite*

```
> mingw32-make test
140 passed, 0 failed
```

Before the x86 code existed, `tests/tac_interpreter.py` ran the three-address
code directly, with its own small version of the runtime library, so the
intermediate code could be compared with Python early. Table 16 lists the
other checks made during development.

*Table 16: Other checks made during development*

| Check | Result |
|-------|--------|
| Tokens compared with Python's `tokenize` on standard library files | Same, apart from syntax Krait leaves out |
| 3000 random expressions compared with Python's `ast` module | All trees the same |
| More than 8000 front-end programs with random changes | No crash, and no accepted program failed in Python with a syntax or type error |
| Runtime library printing compared with Python on 7,017 values | No differences |
| Random programs compiled to `.exe` and run against Python | The first 150 found one bug; after the fix, 521 new programs gave the same output as Python |

The bug found by the random programs was a temp kept in `%eax` (Section 7.4)
that was lost when the next instruction changed `%eax`. A check in the generator
now stops with an internal error if a temp is ever lost from `%eax` again.

## 11. Conclusion

Krait compiles a typed subset of Python into a native 32-bit Windows program. It
has every phase of a compiler: a Flex lexer that handles indentation
(Section 2), a Bison LALR(1) parser with error recovery (Section 3), semantic
analysis with symbol tables and type inference (Section 4), three-address code
(Section 5), an optimizer with nine optimizations (Section 6), an x86 code
generator (Section 7) and a runtime library (Section 8). It can be used from the
command line or a desktop window (Section 9).

Because every Krait program is also a Python program, real Python checks the
compiler's output. All 140 tests pass, with and without the optimizer
(Section 10).

These limits follow from fixed types and were accepted for the project:

- `int` is 32-bit, so very large results wrap around.
- An `int` stored in a `float` becomes a float: `x: float = 5` prints `5.0`.
- `int ** int` is an `int`. A negative literal exponent such as `2 ** -1` gives a `float`.
- Strings are bytes, so `len()` counts bytes for non-English text.
