def area(w: int, h: int) -> int:
    scale = 2
    unused = w * 100
    result = (w * h) * scale + (w * h) * 1 + 0
    if scale > 5:
        print("never")
    return result ** 1


size = 4 * 8 - 2
print(area(size, 3), -7 // 2, size % 7)
