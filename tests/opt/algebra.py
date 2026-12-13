# Algebraic simplification: x + 0, x * 1, x * 2, x ** 2, x - x, ...


def simplify(x: int, f: float) -> float:
    a = x + 0
    b = 1 * a
    c = b * 2
    d = c ** 2
    e = d - d + x // 1 + x % 1
    g = f * 1.0 + f ** 2 + f - 0.0
    h = 0 - x
    return a + b + c + d + e + h + g


def kept(f: float) -> float:
    return f + 0.0 + f * 0.0


print(simplify(5, 1.5), kept(-0.0), kept(2.0))
