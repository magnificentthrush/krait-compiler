break
continue
return 5


def no_return(n: int) -> int:
    if n > 0:
        return 1


def falls_out_of_loop() -> int:
    while True:
        break


def wrong_type() -> int:
    return "one"


def empty_return() -> int:
    return


def not_declared():
    return 1


def unreachable() -> int:
    return 1
    print("never")
    print("never")


def outer() -> None:
    def inner() -> None:
        pass
    class Inner:
        pass


if True:
    from dataclasses import dataclass

1 + 1
