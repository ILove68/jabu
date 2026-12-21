# Opcionais e erros

A Jabu não tem `null` solto nem exceções escondidas. Quando um valor pode faltar ou uma operação pode
falhar, isso aparece no **tipo**, e o compilador obriga você a tratar.

## Opcionais: `T?`

`int?` é "um `int` ou `none`".

```jabu
struct Usuario {
    nome: str
    email: str?
}

fn main() {
    let ana = Usuario { nome: "Ana", email: "ana@x.com" }
    let bia = Usuario { nome: "Bia", email: none }

    // ?? dá um valor padrão quando é none
    print(ana.email ?? "sem email")
    print(bia.email ?? "sem email")

    // if let abre o opcional só quando tem valor
    if let email = ana.email {
        print("mandando para {email}")
    } else {
        print("não tem email")
    }

    // comparar com none
    print(bia.email == none)

    var contador: int? = none
    contador = 3
    print(contador ?? 0)
}
```

Usar um `int?` como se fosse `int` é erro de compilação: abra com `??` ou `if let`.

## Erros: `T ! E`

`int ! str` é "um `int`, ou um erro do tipo `str`". Uma função que pode falhar mostra isso no tipo:

```jabu
fn dividir(a: int, b: int): int ! str {
    if b == 0 {
        return error("divisão por zero")
    }
    return a / b
}

// ! str sozinho: não devolve nada, mas pode falhar
fn salvar(nome: str): ! str {
    if nome == "" {
        return error("nome vazio")
    }
    print("salvei {nome}")
}

fn main() {
    print(dividir(10, 2) catch 0)
    print(dividir(10, 0) catch -1)
    salvar("Ana") catch e {
        print("falhou: {e}")
    }
}
```

## O try/catch da Jabu

Em outras linguagens:

```
try {
    let x = dividir(10, 0)
    print(x)
} catch (e) {
    print("deu ruim: " + e)
}
```

Na Jabu, o `catch` vai **colado na chamada que pode falhar**, então dá para ver exatamente qual linha trata qual erro:

```jabu
fn dividir(a: int, b: int): int ! str {
    if b == 0 {
        return error("divisão por zero")
    }
    return a / b
}

fn main() {
    // 1. valor padrão: se falhar, usa 0
    let a = dividir(10, 0) catch 0
    print(a)

    // 2. bloco: recebe o erro em e. O bloco precisa sair (return, break ou continue),
    //    porque x não teria valor
    let x = dividir(10, 0) catch e {
        print("deu ruim: {e}")
        return
    }
    print(x)
}
```

Num laço, o bloco pode usar `continue` para pular só aquele item:

```jabu
fn idade(texto: str): int ! str {
    return texto.to_int()?
}

fn main() {
    for texto in ["20", "vinte", "35"] {
        let n = idade(texto) catch e {
            print("ignorando: {e}")
            continue
        }
        print(n + 1)
    }
}
```

## Passando o erro para cima: `?`

Dentro de uma função que também pode falhar, `?` diz "se deu erro, devolve esse erro agora".
É o equivalente a não colocar `try` e deixar a exceção subir, só que visível:

```jabu
fn dividir(a: int, b: int): int ! str {
    if b == 0 {
        return error("divisão por zero")
    }
    return a / b
}

fn media(valores: [int]): int ! str {
    var soma = 0
    for v in valores {
        soma = soma + v
    }
    return dividir(soma, valores.length)?
}

fn main() {
    print(media([1, 2, 3]) catch 0)
    let m = media([]) catch e {
        print("não deu: {e}")
        return
    }
    print(m)
}
```

`?` também funciona com opcionais: numa função que devolve `T?`, `valor?` devolve `none` se o valor for `none`.

```jabu
struct Usuario {
    nome: str
    email: str?
}

fn email_de(usuarios: {str: Usuario}, nome: str): str? {
    let u = usuarios.get(nome)?
    return u.email
}

fn main() {
    var usuarios: {str: Usuario} = {}
    usuarios["ana"] = Usuario { nome: "Ana", email: "ana@x.com" }
    print(email_de(usuarios, "ana") ?? "nada")
    print(email_de(usuarios, "zé") ?? "nada")
}
```

## Resumo

| Escrita | Significado |
|---|---|
| `T?` | um `T` ou `none` |
| `x ?? padrão` | o valor de `x`, ou o padrão se for `none` |
| `if let v = x { }` | roda o bloco só se `x` tiver valor |
| `T ! E` | um `T`, ou um erro do tipo `E` |
| `! E` | nada, ou um erro |
| `return error(e)` | falha com o erro `e` |
| `f() catch padrão` | o valor, ou o padrão se falhar |
| `f() catch e { ... }` | trata o erro no bloco |
| `f()?` | passa o erro (ou o `none`) para quem chamou |

Um erro nunca é ignorado sem querer: chamar uma função `! str` sem `catch` nem `?` é erro de compilação.
