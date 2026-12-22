limite = 10000000
composto = [False] * (limite + 1)
total = 0
for i in range(2, limite + 1):
    if not composto[i]:
        total += 1
        for j in range(i * i, limite + 1, i):
            composto[j] = True
print(total)
