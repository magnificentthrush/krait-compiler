# List literals, indexing, updates, append, pop, repeat and loops.
from dataclasses import dataclass


@dataclass
class Pair:
    left: int
    right: float = 0.5


def grow(items: list[int]) -> int:
    items.append(len(items))
    return 1


values = [10, 20, 30]
values[0] = 5
values[-1] += 7
values[grow(values)] *= 3
zeros = [0.0] * 3
zeros[1] = 1.5
total = 0
for v in values:
    total += v
    if v == 5:
        values.append(100)
popped = values.pop()
values.pop()
pairs = [Pair(1), Pair(2, 2.5)]
pairs[1].left += 40
print(total, popped, len(values), zeros[1])
print(pairs[0].right + pairs[1].right, pairs[1].left)
nested = [[1, 2], [3, 4]]
nested[1][0] = nested[0][1] * 10
print(nested[1][0], len(nested))
