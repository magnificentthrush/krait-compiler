# Every automatic and written conversion.
n = 7
half: float = n
ratio = n / 2
mixed = n * 1.5
flag = True
number = flag + 1
power = 2 ** -1
whole = 2 ** 3
lowest = -2147483648
same = +n

values: list[float] = [1, 2.5, True]
zeros: list[float] = [0] * 3
grid = [[0] * 2, [1, 1]]
half = flag

print(int("12") + int(2.9) + int(flag), float("1.5"), str(n) + "!", bool(n), str("same"))
print(min(1, 2.5), max(3, 4), abs(-2.5), abs(flag))
if n:
    print("n is not zero")
if not values and not "text":
    print("never")
while 1:
    break
half += n
print(flag == True, flag < 2, half > n, "a" < "b")
