# Comparisons, not, and short-circuit and / or.
a = 3
b = 7
ok = a < b
both = a < b and b < 10
either = a > b or b == 7
neither = not (a == b or b == 0)
flag = bool(a)
ratio = 0.0
if a != 0 and b / a > 2.0:
    ratio = b / a
if not ok or a >= b:
    a = 0
elif a == 3 and (b > 5 or b < -5):
    a = 1
else:
    a = 2
