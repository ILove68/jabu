# Structs

Uma struct junta vários valores num tipo seu. O nome começa com letra maiúscula.

```jabu
struct Ponto {
    x: int
    y: int
}

struct Usuario {
    nome: str
    idade: int
    casa: Ponto
}

fn main() {
    var ana = Usuario { nome: "Ana", idade: 20, casa: Ponto { x: 1, y: 2 } }
    print(ana.nome)

    ana.idade = ana.idade + 1
    ana.casa.x = 10
    print(ana)
}
```

Quando você cria uma struct, preenche todos os campos. Pra mudar um campo depois, a variável precisa ser `var`.

O `print` mostra a struct inteira, o que ajuda muito quando você quer ver o que tem dentro.

## Funções que recebem e devolvem structs

```jabu
struct Ponto {
    x: int
    y: int
}

fn mover(p: Ponto, quanto: int): Ponto {
    return Ponto { x: p.x + quanto, y: p.y + quanto }
}

fn main() {
    let inicio = Ponto { x: 0, y: 0 }
    print(mover(inicio, 5))
}
```

## Campo que pode faltar

Se um campo nem sempre tem valor, coloca `?` no tipo e usa `none` quando não tiver:

```jabu
struct Usuario {
    nome: str
    apelido: str?
}

fn main() {
    let ana = Usuario { nome: "Ana", apelido: "Aninha" }
    let bia = Usuario { nome: "Bia", apelido: none }
    print(ana.apelido ?? ana.nome)
    print(bia.apelido ?? bia.nome)
}
```

Mais sobre isso em [Opcionais e erros](08-opcionais-e-erros.md).
