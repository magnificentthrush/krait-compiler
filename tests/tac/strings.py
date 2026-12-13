# Joining, comparing, indexing and converting strings.
name = "krait"
greeting = "hi " + name + "!"
first = name[0]
last = name[-1]
size = len(greeting)
ordered = "apple" < "banana"
same = name == "krait"
text = str(3.5) + " " + str(True) + " " + str(-12)
number = int("42") + 1
ratio = float("2.5") * 2
empty = bool("")
print(greeting, first, last, size, ordered, same, sep="|")
print(text, number, ratio, empty, end="")
print("", "done", sep="")
if name != "python" and not empty:
    print("not empty")
