# comment first

def fact(n: int) -> int:
    """doc
    string"""
    if n <= 1:

        # odd comment
        return 1
    return n * \
        fact(n - 1)

xs = [1, 0xFF,
      1_000, .5e3]
s = 'a\tb' "c\x41"
if xs[0]: x = -1
while True:
    while 1:
        pass
