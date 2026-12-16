# Objects with float fields, lists of floats and of objects, repeated lists
class Point:
    def __init__(self, x: float, y: float):
        self.x = x
        self.y = y

    def scaled(self, k: float) -> "Point":
        return Point(self.x * k, self.y * k)

    def length2(self) -> float:
        return self.x * self.x + self.y * self.y


points: list[Point] = []
for i in range(4):
    points.append(Point(float(i), float(i) / 2.0))
total = 0.0
for p in points:
    q = p.scaled(2.0)
    total += q.length2()
    print(q.x, q.y)
print(total)
weights = [0.5] * 3
weights[1] = weights[0] + weights[-1]
weights.append(9.75)
print(weights[1], len(weights), weights.pop(), len(weights))
grid = [0] * 5
grid[-1] = 4
print(grid[4], grid[0])
