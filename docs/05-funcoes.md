# Funções

Uma função é um pedaço de código com nome, que você chama quando precisa.

```jabu
fn dobro(x: int): int {
    return x * 2
}

fn saudar(nome: str) {
    print("Olá, {nome}!")
}

fn main() {
    print(dobro(21))
    saudar("Ana")
}
```

- Cada parâmetro tem um tipo: `x: int`.
- O que a função devolve vem depois dos parênteses: `: int`. Se não devolve nada, não escreve.
- A ordem no arquivo não importa. Pode chamar uma função que está mais pra baixo.

## Uma função que chama ela mesma

```jabu
fn fatorial(n: int): int {
    if n <= 1 {
        return 1
    }
    return n * fatorial(n - 1)
}

fn main() {
    print(fatorial(10))
}
```

## Passando uma função pra outra

Uma função também é um valor. Dá pra guardar numa variável ou passar como parâmetro. O tipo dela é escrito assim: `fn(int): int`.

```jabu
fn dobro(x: int): int {
    return x * 2
}

fn triplo(x: int): int {
    return x * 3
}

fn aplicar(f: fn(int): int, valor: int): int {
    return f(valor)
}

fn main() {
    print(aplicar(dobro, 5))    // 10
    print(aplicar(triplo, 5))   // 15

    let contas: [fn(int): int] = [dobro, triplo]
    for conta in contas {
        print(conta(7))
    }
}
```

É assim que funcionam as rotas de uma API: cada rota guarda a função que vai responder.
