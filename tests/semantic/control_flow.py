# Functions that always return, in ways the compiler has to work out.
limit = 3


def sign(n: int) -> str:
    """Every branch returns."""
    if n < 0:
        return "negative"
    elif n == 0:
        return "zero"
    else:
        return "positive"


def first_square_above(n: int) -> int:
    i = 0
    while True:
        if i * i > n:
            return i * i
        for skip in range(3):
            break
        i += 1


def is_even(n: int) -> bool:
    if n == 0:
        return True
    return is_odd(n - 1)


def is_odd(n: int) -> bool:
    if n == 0:
        return False
    return is_even(n - 1)


def raise_limit() -> None:
    global limit
    limit += 1


def shadow() -> int:
    limit = 100
    return limit


def nothing(n: int):
    if n > 0:
        return None
    return


raise_limit()
nothing(1)
max = 2
print(sign(-4), first_square_above(50), is_even(10), limit, shadow(), max, __name__ == "__main__")
