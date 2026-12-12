# Fields found in __init__, methods, structs with defaults, and None.
from dataclasses import dataclass


@dataclass
class Size:
    width: int
    height: int = 2
    scale: float = 1

    def area(self) -> float:
        return self.width * self.height * self.scale


class Tree:
    """A binary search tree."""

    count: int = 0

    def __init__(self, value: int, size: Size):
        self.value = value
        self.size = size
        self.twice = value * 2
        self.label = "node " + str(value)
        self.left: "Tree" = None
        self.right: "Tree" = None

    def insert(self, value: int) -> None:
        if value < self.value:
            if self.left is None:
                self.left = Tree(value, self.size)
            else:
                self.left.insert(value)
        elif self.right is None:
            self.right = Tree(value, self.size)
        else:
            self.right.insert(value)

    def depth(self) -> int:
        left = 0
        right = 0
        if self.left:
            left = self.left.depth()
        if self.right is not None:
            right = self.right.depth()
        return max(left, right) + 1


def find(node: Tree, value: int) -> Tree:
    if node is None:
        return None
    if node.value == value:
        return node
    if value < node.value:
        return find(node.left, value)
    return find(node.right, value)


root = Tree(50, Size(3))
for value in [30, 70, 20, 40, 60, 80, 10]:
    root.insert(value)
trees = [root, root.left, None]
trees[0].count += 1
print(root.depth(), find(root, 60).label, find(root, 99) is None, trees[1] is root.left)
print(root.size.area(), Size(2, 3, 0.5).area(), root.count, root.twice)
