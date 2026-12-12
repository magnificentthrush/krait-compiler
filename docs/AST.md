# The checked syntax tree

This is the contract between the front end (Yawar) and the back end (Muaz and
Bilal).
After `analyze()` finishes without errors, the back end receives a `Program *`
and can rely on everything below. The structures are in
[`src/frontend/ast.h`](../src/frontend/ast.h).

See it for any program with `krait --typed-ast file.py` and `krait --symbols file.py`.

## Where to start

`backend_run(program, options)` in `src/backend/backend.c` is called once the
program has no errors.

| Need | Where |
|------|-------|
| Code that runs at startup | `program->body`, skipping `ST_FUNC`, `ST_CLASS` and `ST_IMPORT` |
| Functions | `program->funcs`, a list of `FuncDef` |
| Classes and their methods | `program->classes`, then `cls->methods` |
| Global variables | `program->globals->symbols` with kind `SYM_GLOBAL` |

## Types

Every expression has `e->type`. Compare kinds with `e->type->kind`, and get the
size with `type_size()`.

- Both sides of an arithmetic operator or comparison have **the same type**.
- Every conversion is an `EX_CAST` node: from `e->cast.operand->type` to `e->type`.
- Conditions of `if`, `while` and `not`, and both sides of `and` / `or`, are always `bool`.
- An assigned value, argument or return value has exactly the type of its destination.

The casts that can appear:

| To | From | Meaning |
|----|------|---------|
| `int` | `bool`, `float`, `str` | `float` is cut toward zero; `str` is parsed, and bad text is a runtime error |
| `float` | `bool`, `int`, `str` | |
| `str` | `bool`, `int`, `float` | the text `print` would show |
| `bool` | `int`, `float`, `str`, `list`, class | false for `0`, `0.0`, `""`, an empty list and `None` |

## Expressions

| Kind | Notes |
|------|-------|
| `EX_INT` | fits in 32 bits |
| `EX_NONE` | a null reference; its type is the class it is used as |
| `EX_NAME` | `name.sym` is the variable, with its `kind`, `size` and `offset` |
| `EX_LIST` | every element has type `e->type->elem` |
| `EX_UNARY` | `OP_NEG` on `int` or `float`, `OP_NOT` on `bool`. `OP_POS` never appears |
| `EX_BINARY` | `int`, `float`, `str + str`, or `list * int` (repeat the elements) |
| `EX_COMPARE` | `int`, `float`, `bool`, `str`. `OP_IS` and `OP_IS_NOT` compare references |
| `EX_LOGICAL` | must not evaluate the right side when the left side decides |
| `EX_ATTR` | `attr.field->offset` is the position in the object |
| `EX_INDEX` | on a `list`, or on a `str` (gives a `str` of length 1) |

### Calls

Look at `call.kind`, not at `call.callee`.

| `call.kind` | Use |
|-------------|-----|
| `CALL_FUNCTION` | `call.func` and `call.args` |
| `CALL_METHOD` | `call.func`, with `call.self` passed as the first argument |
| `CALL_CONSTRUCTOR` | `call.cls` and `call.args`, see below |
| `CALL_BUILTIN` | `call.builtin`; `call.self` is the list for `BI_APPEND` and `BI_POP` |

- `print` always has `call.sep` and `call.end`, filled with `" "` and `"\n"` when not written.
- `int()`, `float()`, `str()`, `bool()` and `range()` never appear as calls.

**Creating an object** of class `cls`:

1. Allocate `cls->scope->var_bytes` bytes, all zero.
2. Store `field->init` into each field that has one.
3. If `cls->is_struct`, store `args[i]` into `cls->fields[i]`. There is always one
   argument per field, because defaults are already filled in.
4. Otherwise, if `cls->init` is set, call it with the new object and the arguments.

## Statements

| Kind | Notes |
|------|-------|
| `ST_ASSIGN` | `assign.value` is NULL for a declaration such as `x: int`; skip it |
| `ST_UPDATE` | `x op= value`. Evaluate the object and index of the target only once |
| `ST_FOR` with `is_range` | use `start`, `stop` and `step`, which are always set |
| `ST_FOR` without `is_range` | `iterable` is a list |
| `ST_RETURN` | `expr` is NULL when the function returns nothing |
| `ST_EXPR` | the value is thrown away; a lone string is a docstring |
| `ST_GLOBAL`, `ST_PASS`, `ST_IMPORT` | no code needed |

`elif` is an `ST_IF` inside `if_.otherwise`.

## Storage

Sizes and offsets are in bytes, and each area starts at 0:

| Symbol kind | Offset counts from | Area size |
|-------------|--------------------|-----------|
| `SYM_GLOBAL` | start of all globals | `program->globals->var_bytes` |
| `SYM_LOCAL` | start of the function's locals | `func->scope->var_bytes` |
| `SYM_PARAM` | start of the function's parameters | `func->scope->param_bytes` |
| `SYM_FIELD` | start of the object | `cls->scope->var_bytes` |

With a normal cdecl frame, a parameter is at `8 + offset(%ebp)`.

Start globals and locals at zero. A variable can be read before it has a value
if its only assignment is in a branch that did not run.

## Python rules the front end does not handle

These decide whether the output matches real Python:

- `//` and `%` round toward negative infinity: `-7 // 2` is `-4`, and `-7 % 3` is `2`.
- `for i in range(...)` counts with a hidden counter. Changing `i` in the body does not
  change the loop, and `i` keeps its last value afterwards.
- `stop` and `step` of a range are evaluated once, before the loop.
- `for x in items` reads the length again on every round, so items appended in the loop are visited.
- A negative index counts from the end. An index outside the list is a runtime error.
- `print` shows `True` and `False` for `bool`, and `3.0` for a whole `float`.
- Division by zero and using a field or method of `None` are runtime errors.
