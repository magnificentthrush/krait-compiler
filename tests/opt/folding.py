# Constant folding and constant propagation, with Python's rounding.
width = 6
height = width * 2 + 1
area = width * height
floor = -7 // 2
rest = -7 % 3
big = 2 ** 10
half = 7 / 2
fdiv = -7.5 // 2.0
fmod = -7.5 % 2.0
small = width < height and not (area == 0)
count = int(9.99) + int(-9.99)
print(height, area, floor, rest, big, half, fdiv, fmod, small, count)
