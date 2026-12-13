# Dead code, unreachable code and jumps.
DEBUG = False


def sign(n: int) -> int:
    unused = n * 100
    if n > 0:
        return 1
        print("never")
    elif n < 0:
        return -1
    while False:
        n += 1
    return 0


def first_even(items: list[int]) -> int:
    for item in items:
        if item % 2 == 0:
            return item
        else:
            continue
    return -1


if DEBUG and sign(3) > 0:
    print("debug")
print(sign(5), sign(-5), sign(0), first_even([3, 5, 8, 9]))
