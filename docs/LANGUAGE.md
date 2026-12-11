# The Krait language

Krait is a subset of Python 3. Every program Krait accepts also runs under
normal Python. The difference is that Krait knows the type of everything before
the program runs, so types must be written on function parameters and can be
worked out everywhere else.

```python
from dataclasses import dataclass

@dataclass
class Point:            # a struct
    x: int
    y: int

class Counter:          # a class
    def __init__(self, start: int):
        self.value = start

    def add(self, n: int) -> None:
        self.value += n

def total(points: list[Point]) -> int:
    result = 0
    for p in points:
        result += p.x * p.y
    return result

c = Counter(10)
c.add(total([Point(1, 2), Point(3, 4)]))
print("value:", c.value)
```

## Types

| Type | Size | Notes |
|------|------|-------|
| `int` | 4 bytes | 32-bit signed |
| `float` | 8 bytes | double precision |
| `bool` | 4 bytes | `True` or `False` |
| `str` | 4 bytes | reference, cannot be changed |
| `list[T]` | 4 bytes | reference to an array that can grow |
| class name | 4 bytes | reference to an object, may be `None` |

- A variable gets its type from its **first assignment** and keeps it.
- `bool` converts to `int`, and `int` converts to `float`, when needed. Nothing
  else converts by itself. Use `int()`, `float()`, `str()` or `bool()`.
- An empty list or `None` needs a written type: `items: list[int] = []`.

## Statements

| Statement | Form |
|-----------|------|
| Assignment | `x = 1`, `x: float = 1`, `p.x = 1`, `a[i] = 1` |
| Update | `+=` `-=` `*=` `/=` `//=` `%=` `**=` |
| Branch | `if` / `elif` / `else` |
| Loop | `while`, `for x in range(...)`, `for x in some_list`, `break`, `continue` |
| Function | `def name(a: int, b: str) -> int:` (no `->` means it returns nothing) |
| Class | `class Name:` with `__init__`, methods and fields |
| Struct | `@dataclass` before a class with typed fields; the constructor is made for you |
| Other | `return`, `pass`, `global` |

## Expressions

From loosest to tightest:

| Operators | Operands |
|-----------|----------|
| `or` | `bool` |
| `and` | `bool` |
| `not` | anything that can be a condition |
| `==` `!=` `<` `<=` `>` `>=` | two numbers or two strings |
| `is` `is not` | objects and `None` |
| `+` `-` | numbers; `+` also joins strings |
| `*` `/` `//` `%` | numbers; `list * int` repeats a list |
| unary `-` `+` | numbers |
| `**` | numbers, groups to the right |
| `f(x)` `a[i]` `p.x` | |

Built-in functions: `print` (with `sep=` and `end=`), `input`, `len`, `range`,
`int`, `float`, `str`, `bool`, `abs`, `min` and `max` (two values).
List methods: `append(x)`, `pop()`.

## Class rules

- A class field is declared by assigning it in `__init__` (`self.x = ...`) or by
  writing `x: int` in the class body.
- The type of `self.x = value` is worked out when `value` uses only parameters,
  literals, functions and classes. Otherwise write `self.x: int = value`.
- There is no inheritance, and `__init__` is the only special method.

## Not supported

Exceptions, `import` (other than `dataclass`), inheritance, lambdas, nested
functions, default and keyword arguments, tuples, dictionaries, slices,
comprehensions, f-strings, bitwise operators and chained comparisons
(`a < b < c`). Krait reports an error for each of these.

## Where the result can differ from Python

These follow from fixed types, and are accepted limits of the project:

- `int` is 32-bit, so very large results wrap around.
- An `int` stored in a `float` becomes a float: `x: float = 5` prints `5.0`.
- `int ** int` is an `int`. A negative literal exponent such as `2 ** -1` gives a `float`.
- Strings are bytes, so `len()` counts bytes for non-English text.
