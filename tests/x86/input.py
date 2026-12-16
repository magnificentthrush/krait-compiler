# input() reads one line from standard input; the test runner feeds input.txt
name = input()
count = int(input())
total = 0.0
for i in range(count):
    total += float(input())
print("Hello, " + name)
print(count, total, total / float(count))
