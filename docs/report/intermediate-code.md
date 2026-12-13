# Krait: intermediate code and optimization report

CS424 Compiler Construction, term project. This part covers report items 5 and
6: intermediate code generation and code optimization. Items 1 to 4 and 8 are
in the [front-end report](front-end.md), and item 7 is in the report by Bilal.

All output below was produced by the compiler. The programs are in
[`samples`](samples).

## 1. Where this part sits

```
checked tree -> three-address code -> optimizer -> three-address code -> x86
                \__________________ Muaz _____________________/
```

The front end hands over a checked tree: every expression has a type and every
conversion is an explicit cast (see [AST.md](../AST.md)). The generator in
`src/backend/tac_gen.c` turns it into three-address code. The optimizer in
`src/backend/optimize.c` reads that code and writes better code in the same
format, so the x86 code generator works with or without it. The format itself
is in `src/backend/tac.h`, which is the contract with the x86 back end.

## 2. Intermediate code

### Format

Each instruction is a quadruple: an operation, up to two arguments and a
result.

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

Operands are temps (`t1`, `t2`, numbered per function), variables (the
symbols from the symbol table, with their size and offset), constants and
`None`. Every operand has one of three classes, which decides how much space
it needs on 32-bit x86:

| Class | Bytes | Holds |
|-------|-------|-------|
| int | 4 | `int` and `bool` |
| float | 8 | `float` |
| reference | 4 | `str`, `list` and objects; `None` is 0 |

Strings, lists, input and object memory are handled by a small runtime
library, which the code calls by name: `krait_print_int`, `krait_str_concat`,
`krait_list_at` and so on. `tac.h` lists all of them with their arguments.

### How each construct is translated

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

Python decides the order of evaluation, and the code keeps it. A global
variable read before a call is copied into a temp first, because the call may
change it, and `x[i] += f()` evaluates `x` and `i` only once.

### Example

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

Some things to note:

- Globals and locals are listed with the offsets from the symbol table.
- `a.owner` reads offset 0 and `a.balance` offset 4: the field offsets of `Account`.
- `v % 2 != 0 and v > 0` became two `ifFalse` jumps to `L4`, so `v > 0` is not
  evaluated when `v` is even.
- `i * 1.5` became `(float) i` first: the cast the front end inserted.
- The list `[3, -5, 8, 9]` is built with one `krait_list_push` and one store per element.
- The loop over `values` copies the list into `t1` first, as Python iterates
  the list itself, even if the variable changes.

## 3. Code optimization

### Optimizations

The optimizer splits each function into basic blocks: a block starts at a label
or after a jump, and ends at a jump or a return.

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
folded, so it still stops the program at run time. For `float` only exact
rules are used: `x + 0.0` is kept, because it is not `x` when `x` is `-0.0`,
and `x * 0.0` is kept because of infinities and NaN.

A call can change any global variable and any object, so at each call the
optimizer forgets what it knew about globals and memory. Locals and temps are
not affected.

### Example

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

What happened in `area`:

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
changed the global `size`.

`--no-opt` turns the optimizer off, which the x86 tests use to compare the
output with and without it.

## 4. Testing

`mingw32-make test` checks the intermediate code in three ways:

| Folder | Check |
|--------|-------|
| `tests/tac` | the code for small programs is the same as the saved code |
| `tests/opt` | one program per optimization, with the code before and after |
| all of `examples`, `tests/tac` and `tests/opt` | the code is run and must print the same as Python, with and without the optimizer |

There is no x86 code yet to run, so `tests/tac_interpreter.py` runs the three-
address code directly. It reads the printed code, follows the meaning of each
instruction given in `tac.h`, and has its own small version of the runtime
library. It also prints the global variables at the end, which are compared
with Python's values for the programs that print little.

```
> python tests/run_tests.py
90 passed, 0 failed
```
