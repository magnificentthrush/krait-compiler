# Strings: joining, indexing, comparing, converting
s = "Krait"
t = s + " compiler"
print(t, len(t), t[0], t[-1], t[6])
print(s == "Krait", s != "krait", s < "Kraiu", "abc" > "abd")
print("n=" + str(42) + ", f=" + str(2.5) + ", b=" + str(True))
print(int("123") + 1, int("-8"), float("2.25") * 2.0)
word = ""
for i in range(5):
    word = word + s[i]
    print(word)
print('quote " and backslash \\ and tab\tend')
