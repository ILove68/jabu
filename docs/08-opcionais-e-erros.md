# Opcionais e erros

Tem duas coisas que acontecem o tempo todo num programa: um valor que pode não existir, e uma operação que pode dar errado. Na Jabu as duas aparecem no tipo, e o compilador não deixa você esquecer de tratar.

## Valor que pode não existir: `T?`

`int?` quer dizer "um número, ou nada". O "nada" se escreve `none`.

```jabu
fn main() {
    let idades = {"Ana": 20}

    // ?? usa um valor padrão quando não tem nada
    print(idades.get("Ana") ?? 0)   // 20
    print(idades.get("Zé") ?? 0)    // 0

    // if let só entra quando tem valor
    if let idade = idades.get("Ana") {
        print("a Ana tem {idade}")
    } else {
        print("não achei a Ana")
    }
}
```

Você não consegue usar um `int?` como se fosse `int` direto. Tem que abrir ele antes, com `??` ou `if let`. É isso que evita aquele erro clássico de valor vazio no meio do programa.

Pra criar seus próprios opcionais:

```jabu
fn procurar(nomes: [str], alvo: str): int? {
    for i, nome in nomes {
        if nome == alvo {
            return i
        }
    }
    return none
}

fn main() {
    let nomes = ["Ana", "Bia"]
    print(procurar(nomes, "Bia") ?? -1)   // 1
    print(procurar(nomes, "Zé") == none)  // true
}
```

## Operação que pode dar errado: `T ! E`

`int ! str` quer dizer "um número, ou um erro com uma mensagem". A função mostra no tipo que pode falhar, e usa `return error(...)` quando falha:

```jabu
fn dividir(a: int, b: int): int ! str {
    if b == 0 {
        return error("não dá pra dividir por zero")
    }
    return a / b
}

fn main() {
    print(dividir(10, 2) catch 0)   // 5
    print(dividir(10, 0) catch 0)   // 0
}
```

Se a função não devolve nada mas pode falhar, o tipo é só `! str`:

```jabu
fn salvar(nome: str): ! str {
    if nome == "" {
        return error("o nome está vazio")
    }
    print("salvei {nome}")
}

fn main() {
    salvar("Ana") catch e {
        print("deu erro: {e}")
    }
    salvar("") catch e {
        print("deu erro: {e}")
    }
}
```

## O `catch`: o try/catch da Jabu

O `catch` vai colado na chamada que pode falhar. Tem duas formas.

**Com um valor padrão**, quando você só quer seguir em frente:

```jabu
fn main() {
    let numero = "abc".to_int() catch 0
    print(numero)
}
```

**Com um bloco**, quando você quer fazer alguma coisa com o erro. O erro chega na variável que você escolher (aqui, `e`):

```jabu
fn main() {
    let numero = "abc".to_int() catch e {
        print("não consegui: {e}")
        return
    }
    print(numero)
}
```

Repara no `return` dentro do bloco. Se deu erro, `numero` não tem valor, então o bloco precisa sair dali. Pode ser `return`, ou `break` e `continue` dentro de um laço:

```jabu
fn main() {
    for texto in ["20", "vinte", "35"] {
        let n = texto.to_int() catch e {
            print("pulei: {e}")
            continue
        }
        print(n + 1)
    }
}
```

## Passando o erro pra frente: `?`

Às vezes quem deve decidir o que fazer com o erro é quem chamou a sua função. Aí você usa `?`: se der erro, a sua função para ali e devolve o mesmo erro.

```jabu
fn ler_idade(texto: str): int ! str {
    let idade = texto.to_int()?
    if idade < 0 {
        return error("idade não pode ser negativa")
    }
    return idade
}

fn main() {
    print(ler_idade("30") catch 0)
    let idade = ler_idade("trinta") catch e {
        print(e)
        return
    }
    print(idade)
}
```

O `?` só funciona dentro de uma função que também pode falhar. E se você chamar uma função que pode falhar sem `catch` nem `?`, a Jabu não deixa compilar. Erro esquecido não passa.

## Resumo

| Escrita | Quer dizer |
|---|---|
| `int?` | um número ou `none` |
| `x ?? 0` | o valor de `x`, ou 0 se for `none` |
| `if let v = x { }` | entra só se `x` tiver valor |
| `int ! str` | um número ou um erro |
| `! str` | nada, ou um erro |
| `return error("...")` | falha com essa mensagem |
| `f() catch 0` | se falhar, usa 0 |
| `f() catch e { }` | se falhar, roda o bloco com o erro em `e` |
| `f()?` | se falhar, devolve o erro pra quem chamou |
