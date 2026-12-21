# Valores e variáveis

## `let` e `var`

`let` cria um valor que não muda. `var` cria uma variável que pode mudar.

```jabu
fn main() {
    let nome = "Ana"
    var pontos = 10
    pontos = pontos + 5
    print("{nome} tem {pontos} pontos")
}
```

Tentar mudar um `let` é erro: `'nome' cannot change, declare it with 'var' instead of 'let'`.

O tipo é descoberto sozinho, mas você pode escrever:

```jabu
fn main() {
    let idade: int = 30
    var nomes: [str] = []
    nomes.add("Bia")
    print(idade)
    print(nomes)
}
```

## Tipos básicos

| Tipo | Exemplos |
|---|---|
| `int` | `0`, `42`, `-7` (inteiro de 64 bits) |
| `bool` | `true`, `false` |
| `str` | `"olá"` (texto em UTF-8) |

Outros tipos são montados a partir desses: listas `[int]`, mapas `{str: int}`, opcionais `int?`,
resultados `int ! str`, funções `fn(int): int` e as suas structs.

## Operadores

```jabu
fn main() {
    print(7 + 3)     // 10
    print(7 - 3)     // 4
    print(7 * 3)     // 21
    print(7 / 2)     // 3 (divisão inteira)
    print(7 % 3)     // 1 (resto)
    print(2 > 1 and 3 > 2)   // true
    print(1 > 2 or 2 > 1)    // true
    print(!true)             // false
    print("ana" < "bia")     // true (texto compara em ordem alfabética)
    print("a" + "b")         // ab
}
```

Comparações: `==`, `!=`, `<`, `<=`, `>`, `>=`. `<` e `>` funcionam com números e com textos.

## Sem surpresas

- Uma conta que passa do limite do `int` para o programa com `panic: number too big (overflow)`,
  em vez de virar um número errado.
- Dividir por zero e acessar uma posição que não existe numa lista também param o programa,
  com uma mensagem clara.
