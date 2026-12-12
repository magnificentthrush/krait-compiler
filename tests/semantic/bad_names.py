print(missing)
print(later)
later = 1
early()


def early() -> None:
    pass


early = 5
total = 0


def add(n: int) -> None:
    total += n


def local_first() -> None:
    print(x)
    x = 1


def late_global() -> None:
    print(total)
    global total


def no_such_global() -> None:
    global nothing


def param_global(total: int) -> None:
    global total


def typed_global() -> None:
    global total
    total: int = 4


print(early)
print(len)
global total
