class Account:
    def __init__(self, owner: str):
        self.owner = owner
        self.balance = 0.0

    def deposit(self, amount: float) -> None:
        self.balance += amount


def count_odd(values: list[int]) -> int:
    count = 0
    for v in values:
        if v % 2 != 0 and v > 0:
            count += 1
    return count


a = Account("Muaz")
for i in range(3):
    a.deposit(i * 1.5)
print(a.owner, a.balance, count_odd([3, -5, 8, 9]))
