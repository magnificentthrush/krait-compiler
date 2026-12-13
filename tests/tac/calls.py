# Functions, globals changed by calls, and the order things are evaluated in.
counter = 0


def bump(n: int) -> int:
    global counter
    counter += n
    return counter


def nothing() -> None:
    pass


def power(base: float, exp: int) -> float:
    result = 1.0
    for _ in range(exp):
        result *= base
    return result


# counter is read before bump() changes it
a = counter + bump(5)
b = bump(1) + counter
counter += bump(2)
nothing()
print(a, b, counter, power(1.5, 3))
print(abs(-7), abs(2.5), min(3, -4), max(2.5, 1), min(counter, bump(1)))
