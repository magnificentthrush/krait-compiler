def power(base: int, n: int) -> int:
    result = 1
    while n > 0:
        result *= base
        n -= 1
    return result

print(-power(2, 3) + 4 * 5 ** 2)
