# Decisões e repetições

## `if`, `else if`, `else`

Sem parênteses, com chaves:

```jabu
fn main() {
    let nota = 7
    if nota >= 9 {
        print("ótimo")
    } else if nota >= 6 {
        print("passou")
    } else {
        print("recuperação")
    }
}
```

A condição precisa ser `bool`. `if 1 { }` é erro, então escreva `if x != 0 { }`.

## `while`

```jabu
fn main() {
    var n = 3
    while n > 0 {
        print(n)
        n = n - 1
    }
    print("já!")
}
```

## `for` com intervalo

`1 to 5` vai de 1 até 5, incluindo o 5:

```jabu
fn main() {
    var soma = 0
    for i in 1 to 100 {
        soma = soma + i
    }
    print(soma) // 5050
}
```

## `for` em listas e mapas

```jabu
fn main() {
    let frutas = ["maçã", "banana", "jabuticaba"]
    for fruta in frutas {
        print(fruta)
    }
    for i, fruta in frutas {
        print("{i}: {fruta}")
    }

    let estoque = {"café": 10, "pão": 3}
    for nome, quantidade in estoque {
        print("{nome}: {quantidade}")
    }
}
```

Mapas são percorridos na ordem em que as chaves entraram.

## `break` e `continue`

```jabu
fn main() {
    for i in 1 to 10 {
        if i % 2 == 0 {
            continue     // pula os pares
        }
        if i > 7 {
            break        // para tudo
        }
        print(i)         // 1 3 5 7
    }
}
```
