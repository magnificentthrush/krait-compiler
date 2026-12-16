# Floats: printing as Python does, and Python's rules for // % and **
values = [0.1, 0.5, 2.0, 1e16, 1.5e-7, 123456.789, -0.0, 1e300 * 10.0, 0.1 + 0.2, 1 / 3]
for x in values:
    print(x)
a = 7.5
b = -2.0
print(a / b, a // b, a % b, -a // b, -a % b)
print(2.0 ** 10.0, 2.0 ** -1.0, 9.0 ** 0.5)
print(a > b, a < b, a == 7.5, a != 7.5, b <= -2.0, b >= -1.0)
print(int(a), int(-a), float(3), abs(b), min(a, b), max(a, b))
total = 0.0
for i in range(10):
    total += 0.1
print(total, total == 1.0)
