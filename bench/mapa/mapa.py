contagem = {}
for i in range(1, 1000001):
    chave = f"item{i % 5000}"
    contagem[chave] = contagem.get(chave, 0) + i
soma = 0
for valor in contagem.values():
    soma += valor % 1000
print(f"{len(contagem)} {soma}")
