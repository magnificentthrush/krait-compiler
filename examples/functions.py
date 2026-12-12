# Functions, recursion and a global variable.

calls = 0


def factorial(n: int) -> int:
    if n <= 1:
        return 1
    return n * factorial(n - 1)


def fibonacci(n: int) -> int:
    global calls
    calls += 1
    if n < 2:
        return n
    return fibonacci(n - 1) + fibonacci(n - 2)


def gcd(a: int, b: int) -> int:
    while b != 0:
        rest = a % b
        a = b
        b = rest
    return a


def is_prime(n: int) -> bool:
    if n < 2:
        return False
    i = 2
    while i * i <= n:
        if n % i == 0:
            return False
        i += 1
    return True


def average(a: float, b: float) -> float:
    return (a + b) / 2


def show(label: str, value: int) -> None:
    print(label, value, sep=" = ")


if __name__ == "__main__":
    show("factorial(10)", factorial(10))
    show("fibonacci(15)", fibonacci(15))
    show("calls", calls)
    show("gcd(1071, 462)", gcd(1071, 462))
    print("average:", average(3, 4.5))
    for n in range(20):
        if is_prime(n):
            print(n, end=" ")
    print()
