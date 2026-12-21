# Listas e mapas

## Listas

```jabu
fn main() {
    var nomes = ["Ana", "Bia"]
    nomes.add("Caio")
    nomes[1] = "Beatriz"
    print(nomes)              // ["Ana", "Beatriz", "Caio"]
    print(nomes.length)       // 3
    print(nomes[0])           // Ana
    print(nomes.has("Caio"))  // true

    let removido = nomes.remove(0)
    print(removido)           // Ana

    var vazia: [int] = []     // lista vazia precisa do tipo
    vazia.add(1)
    vazia.clear()
    print(vazia.length)       // 0
}
```

| Método | O que faz |
|---|---|
| `.length` | quantos itens |
| `.add(x)` | coloca no fim |
| `.remove(i)` | tira o item da posição `i` e devolve ele |
| `.has(x)` | `true` se o item está na lista (int, bool ou str) |
| `.clear()` | esvazia |
| `.join(sep)` | junta uma `[str]` num texto |

Listas são **valores**: `let copia = lista` cria uma cópia, e mudar uma não muda a outra.

Acessar uma posição que não existe para o programa com uma mensagem mostrando a posição e o tamanho.

## Mapas

Um mapa guarda valores por chave. As chaves são `str` ou `int`.

```jabu
fn main() {
    var idades = {"Ana": 20, "Bia": 25}
    idades["Caio"] = 30
    idades["Ana"] = 21

    print(idades["Bia"])             // 25
    print(idades.length)             // 3
    print(idades.has("Caio"))        // true
    print(idades.get("Zé") ?? 0)     // 0: get devolve int?, sem parar o programa
    print(idades.keys())             // ["Ana", "Bia", "Caio"]
    print(idades.values())           // [21, 25, 30]

    idades.remove("Bia")

    var estoque: {str: int} = {}     // mapa vazio precisa do tipo
    estoque["café"] = 10
    print(estoque)
}
```

| Método | O que faz |
|---|---|
| `m[k]` | o valor da chave (para o programa se não existir) |
| `m.get(k)` | o valor como opcional: `none` se não existir |
| `m[k] = v` | cria ou troca |
| `.has(k)` | `true` se a chave existe |
| `.remove(k)` | tira a chave |
| `.keys()` / `.values()` | listas, na ordem de inserção |
| `.clear()` | esvazia |
| `.length` | quantas chaves |

Use `m[k]` quando a chave com certeza existe, e `m.get(k) ?? padrão` quando talvez não exista.
