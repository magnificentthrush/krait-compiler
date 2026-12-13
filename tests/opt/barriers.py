# What must not change: a call can change globals and objects.
total = 10


class Counter:
    def __init__(self):
        self.value = 0


def add(n: int) -> int:
    global total
    total += n
    return total


def step(c: Counter) -> None:
    c.value += 1


before = total
after = add(5)
again = total + total
c = Counter()
x = c.value
step(c)
y = c.value
print(before, after, again, x, y)
