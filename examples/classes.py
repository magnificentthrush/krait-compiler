# A struct, a class and a linked list.
from dataclasses import dataclass


@dataclass
class Point:
    x: float
    y: float = 0.0


class Account:
    def __init__(self, owner: str, balance: float):
        self.owner = owner
        self.balance = balance
        self.history: list[float] = []

    def deposit(self, amount: float) -> None:
        self.balance += amount
        self.history.append(amount)

    def withdraw(self, amount: float) -> bool:
        if amount > self.balance:
            return False
        self.deposit(-amount)
        return True


class Node:
    def __init__(self, value: int, next: "Node"):
        self.value = value
        self.next = next


class LinkedList:
    def __init__(self):
        self.head: Node = None
        self.size = 0

    def push(self, value: int) -> None:
        self.head = Node(value, self.head)
        self.size += 1

    def reverse(self) -> None:
        previous: Node = None
        current = self.head
        while current is not None:
            following = current.next
            current.next = previous
            previous = current
            current = following
        self.head = previous

    def show(self) -> None:
        current = self.head
        while current is not None:
            print(current.value, end=" -> ")
            current = current.next
        print("end")


def distance(a: Point, b: Point) -> float:
    return ((a.x - b.x) ** 2 + (a.y - b.y) ** 2) ** 0.5


print("distance:", distance(Point(3.0, 4.0), Point(0.0)))

account = Account("Yawar", 100.0)
account.deposit(50.5)
print(account.withdraw(500.0), account.withdraw(20.25))
print(account.owner, account.balance, len(account.history))

items = LinkedList()
for i in range(5):
    items.push(i)
items.show()
items.reverse()
items.show()
