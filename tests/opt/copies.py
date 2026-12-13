# Copy propagation: values are read from where they came from.


def spread(a: int, b: int) -> int:
    x = a
    y = x
    z = y + b
    w = z
    return w * y


print(spread(3, 4))
