# Funções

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

- Os parâmetros sempre têm tipo.
- O tipo de retorno vem depois de `:`. Sem ele, a função não devolve nada.
- A ordem não importa: uma função pode chamar outra que está mais abaixo no arquivo.
- Parâmetros não mudam dentro da função. Se precisar, copie para um `var`.

## Recursão

```jabu
fn fib(n: int): int {
    if n < 2 {
        return n
    }
    return fib(n - 1) + fib(n - 2)
}

fn main() {
    print(fib(30))
}
```

## Funções como valor

Uma função pode ser guardada numa variável, numa lista ou passada para outra função.
O tipo é escrito como `fn(parâmetros): retorno`.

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
    print(aplicar(dobro, 5))         // 10

    var f = dobro
    f = triplo
    print(f(10))                     // 30

    let todas: [fn(int): int] = [dobro, triplo]
    for g in todas {
        print(g(7))
    }
}
```

É assim que as rotas do `std/http` funcionam: cada rota guarda a função que responde.
