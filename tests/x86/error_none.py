# Using a field of None is a runtime error
class Node:
    def __init__(self, value: int):
        self.value = value
        self.next: Node = None


first = Node(1)
print(first.value)
print(first.next.value)
