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
