# while, for over range, break and continue.
total = 0
for i in range(10):
    if i % 2 == 0:
        continue
    total += i

count = 0
for j in range(10, 0, -3):
    count += 1

n = 27
steps = 0
while n != 1:
    if n % 2 == 0:
        n //= 2
    else:
        n = 3 * n + 1
    steps += 1
    if steps > 1000:
        break

start = 2
stop = 20
step = 4
found = -1
for k in range(start, stop, step):
    stop = 0
    if k * k > 50:
        found = k
        break
