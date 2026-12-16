# Krait: machine code report

CS424 Compiler Construction, term project. This part covers report item 7:
machine code generation, with the runtime library and linking. Items 1 to 4 and
8 are in the [front-end report](front-end.md), and items 5 and 6 are in the
[intermediate code report](intermediate-code.md).

All output below was produced by the compiler. The program is
[`samples/machine.py`](samples/machine.py).

## 1. Where this part sits

```
three-address code -> x86 assembly -> gcc assembles and links -> program.exe
                      \____________________ Bilal ___________________/
```

| File | What it does |
|------|--------------|
| `src/backend/x86_gen.c` | Three-address code to 32-bit x86 assembly, AT&T syntax |
| `src/backend/x86_link.c` | Calls gcc to assemble the code and link it with the runtime library, and runs the program |
| `runtime/krait_runtime.c` | The runtime library: printing, input, strings, lists, objects, errors, Python arithmetic |

The x86 generator reads the format in `src/backend/tac.h`, so it works the same
with or without the optimizer (`--no-opt`).

## 2. Storage and calls

Every function gets a normal stack frame. The symbol table already gives each
variable its size and offset, so the generator only adds a base:

| What | Where | Example |
|------|-------|---------|
| Global variables | one block, `krait_globals`, in `.bss`, so they start at zero | `krait_globals+4` |
| Parameters | above `%ebp`, pushed by the caller | `8(%ebp)` is the first |
| Local variables | below `%ebp`, set to zero by the prologue | `-8(%ebp)` |
| Temporaries | below the locals, 4 or 8 bytes each | `-12(%ebp)` |
| Strings and floats | constants in `.rdata` | `.LS0`, `.LF1` |

```
        | argument 2    |  12(%ebp)
        | argument 1    |   8(%ebp)
        | return address|   4(%ebp)
%ebp -> | saved %ebp    |   0(%ebp)
        | locals        |  -4(%ebp) ...
        | temporaries   |
%esp -> |               |
```

Calls use cdecl, the convention of the C compiler, so the program's functions
and the runtime library call each other the same way:

- The `param` instructions before a `call` are pushed last first. A `float` takes
  8 bytes, everything else 4.
- The caller removes the arguments after the call (`addl $12, %esp`).
- An `int`, `bool` or reference comes back in `%eax`, a `float` in `%st(0)`.
- C names get a `_` on Windows (`_krait_print_int`). Functions of the program are
  named `K.name` and methods `K.Class.method`, so they cannot clash with C names.
- `<main>`, the top-level code, becomes the C `main` function. Returning from it
  ends the program with exit code 0.

## 3. Instruction selection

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

### Using registers well

Two rules keep the code shorter than one load and one store for each
instruction:

- **`%eax` remembers its value.** The generator knows which temp or variable
  `%eax` holds, so it does not load it again. A temp that is read only later in
  the same basic block stays in `%eax` and is never written to the stack. It is
  saved only when something else needs `%eax` first, such as a call. To decide
  this, the generator counts the reads of every temp before it starts.
- **A compare followed by a jump becomes one `cmpl` and one jump.** For
  `t1 = n > 0` followed by `ifFalse t1 goto L2`, with no other reads of `t1`, the
  code is `cmpl $0, %eax` then `jle .L2`, without making `t1` at all.

## 4. Example

The program:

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

The optimized three-address code of `power`:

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

Its x86 code. `result` is a local `float` at `-8(%ebp)`, `base` is the first
parameter at `8(%ebp)` (8 bytes), and `n` follows it at `16(%ebp)`:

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

`total` loops over a list with the runtime library. The list is the first
argument at `8(%ebp)`; the hidden loop counter is a temp at `-16(%ebp)`:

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

The top-level code is `_main`. `power(1.5, 3)` pushes the int, then the two
halves of the float constant, and saves the `float` result from `%st(0)`. The
list `[4, -7, 10]` is built with `krait_list_new` and `krait_list_push`. The
optimizer has already folded `-7 // 2` to `-4`:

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

Global storage and constants, at the end of the file:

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

## 5. The runtime library

`runtime/krait_runtime.c` is plain C, built once by the Makefile into
`build/krait_runtime.o` and linked into every program.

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

A runtime error prints one line and stops with exit code 1, as Python does:

```
> krait --run tests/x86/error_index.py
1
error: list index out of range
```

## 6. Linking and running

`krait program.py` writes the assembly to a temporary `.s` file and runs:

```
gcc -o program.exe program.exe.s build/krait_runtime.o -lm
```

| Option | Does |
|--------|------|
| `--asm` | print the assembly |
| `-o FILE` | choose the name of the `.exe` |
| `--run` | build the `.exe`, then run it |
| `--no-opt` | skip the optimizer, to compare |

The environment variables `KRAIT_CC` and `KRAIT_RUNTIME` choose another C
compiler or runtime library.

Running the example, next to real Python:

```
> krait --run docs/report/samples/machine.py
3.375 7 -4

> python docs/report/samples/machine.py
3.375 7 -4
```

## 7. Testing

`mingw32-make test` builds an `.exe` from every example and every test program,
with and without the optimizer, runs it, and compares what it prints and its
exit code with Python. `tests/x86` adds programs for floats, integers, strings,
input, objects and runtime errors. A program `NAME.py` reads its input from
`NAME.txt`.

```
> mingw32-make test
140 passed, 0 failed
```

Random programs were also compiled and run against Python. They have
arithmetic, comparisons, `and`/`or`, nested `if` and loops with `break` and
`continue`, lists and function calls. The first 150 found one bug: a temp kept
in `%eax` was lost when the next instruction changed `%eax`. After the fix, 521
new programs gave the same output as Python, each with and without the
optimizer. A check in the generator now stops with an internal error if a temp
is ever lost from `%eax` again.
