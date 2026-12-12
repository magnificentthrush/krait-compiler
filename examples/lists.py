# Arrays: sorting, searching and a matrix.


def bubble_sort(values: list[int]) -> None:
    n = len(values)
    for i in range(n - 1):
        swapped = False
        for j in range(n - 1 - i):
            if values[j] > values[j + 1]:
                temp = values[j]
                values[j] = values[j + 1]
                values[j + 1] = temp
                swapped = True
        if not swapped:
            break


def binary_search(values: list[int], wanted: int) -> int:
    low = 0
    high = len(values) - 1
    while low <= high:
        middle = (low + high) // 2
        if values[middle] == wanted:
            return middle
        if values[middle] < wanted:
            low = middle + 1
        else:
            high = middle - 1
    return -1


def multiply(a: list[list[int]], b: list[list[int]]) -> list[list[int]]:
    result: list[list[int]] = []
    for i in range(len(a)):
        row = [0] * len(b[0])
        for j in range(len(b[0])):
            for k in range(len(b)):
                row[j] += a[i][k] * b[k][j]
        result.append(row)
    return result


numbers = [42, 7, 19, 3, 88, 23, 7]
bubble_sort(numbers)
for value in numbers:
    print(value, end=" ")
print()
print("23 is at", binary_search(numbers, 23), "and 50 is at", binary_search(numbers, 50))

squares: list[int] = []
for i in range(5):
    squares.append(i * i)
print("last square:", squares.pop(), "left:", len(squares))

product = multiply([[1, 2], [3, 4]], [[5, 6], [7, 8]])
for row in product:
    print(row[0], row[1])
