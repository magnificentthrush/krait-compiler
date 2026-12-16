# Ints: floor division and modulo with negative numbers, powers, built-ins
for a in [7, -7, 0, 13, -13]:
    for b in [2, -2, 5, -5]:
        print(a, b, a // b, a % b)
print(2 ** 0, 2 ** 10, (-3) ** 3, 10 ** 9)
print(abs(-5), abs(5), min(3, -3), max(3, -3))
x = 2147483647
print(x, -x)
n = 1
steps = 0
while n < 1000000:
    n = n * 3 + 1
    steps += 1
print(n, steps)
