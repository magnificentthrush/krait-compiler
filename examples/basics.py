# Variables, arithmetic, conditions and loops.

count = 10
price = 2.5
name = "Krait"

total = count * price           # int and float give a float
half = count / 4                # / always gives a float
print("total:", total, "half:", half)
print(-7 // 2, -7 % 3, 2 ** 10)         # Python rounds // down
print(name + " compiler", len(name))

for i in range(1, 16):
    if i % 15 == 0:
        print("FizzBuzz")
    elif i % 3 == 0:
        print("Fizz")
    elif i % 5 == 0:
        print("Buzz")
    else:
        print(i)

n = 27
steps = 0
while n != 1:
    if n % 2 == 0:
        n //= 2
    else:
        n = 3 * n + 1
    steps += 1
print("collatz steps:", steps)
