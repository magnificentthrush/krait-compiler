from dataclasses import dataclass

@dataclass
class Point:
    x: int
    y: float = 1

class Node:
    value: int = -1
    next: "Node" = None

    def set(self, value: int) -> None:
        self.value = value

def area(w: float, h: float, label: str) -> float:
    return w * h

def walk(nodes: list[Node], p: Point) -> list[list[int]]:
    return []
