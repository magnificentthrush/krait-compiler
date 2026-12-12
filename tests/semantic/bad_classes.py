from dataclasses import dataclass


@dataclass
class Point:
    x: int
    y: int = 0


class Counter:
    def __init__(self, start: int):
        self.value = start
        self.step = LIMIT
        self.items = []
        self.value: str = "x"

    def add(self, n: int) -> None:
        self.value += n
        self.missing = 1
        self.value: int = 3


class Empty:
    pass


LIMIT = 5
p = Point()
p = Point(1, 2, 3)
p = Point("1")
p.z = 1
p.x = "a"
p.move()
print(p)
c = Counter()
c = Counter(1)
c = p
c.add("x")
print(c.add)
c.value()
print(Counter)
Empty(1)
print(p == p)
print(c is p)
print(p is 1)
print(p == None)
count = 5
print(count.x)
p.x: int = 4
p + p
