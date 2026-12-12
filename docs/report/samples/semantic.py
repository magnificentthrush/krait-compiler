from dataclasses import dataclass

@dataclass
class Point:
    x: float
    y: float = 0.0

def shift(p: Point, by: int) -> float:
    moved = p.x + by
    return moved

p = Point(1.5)
if shift(p, 2):
    print(shift(p, 2))
