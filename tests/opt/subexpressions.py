# Common subexpression elimination inside a block, also for fields.


class Box:
    def __init__(self, w: float, h: float):
        self.w = w
        self.h = h

    def area(self) -> float:
        return self.w * self.h + self.w * self.h

    def grow(self) -> None:
        self.w = self.w + self.h
        self.h = self.w * 2.0


def mix(a: int, b: int) -> int:
    first = (a + b) * (a - b)
    second = (b + a) * (a - b)
    return first + second


box = Box(2.0, 3.0)
box.grow()
print(box.area(), mix(7, 3))
