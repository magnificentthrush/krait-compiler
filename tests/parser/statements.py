from dataclasses import dataclass

@dataclass
class Point:
    x: int
    y: int = 0

class Stack:
    def __init__(self):
        self.items: list[int] = []

    def push(self, value: int) -> None:
        self.items.append(value)

def classify(n: int, name: str,) -> str:
    global count
    count += 1
    if n < 0: return "negative"
    elif n == 0:
        return "zero"
    else:
        pass
    return name

count = 0
grid: list[list[int]] = [[0, 0], [0, 0]]
for i in range(0, 10, 2):
    if i == 4:
        continue
    grid[0][1] = i
while True:
    break
print("done", count, sep=", ", end="")
