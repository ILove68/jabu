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
    apelido: str?
}

fn mover(p: Ponto, quanto: int): Ponto {
    return Ponto { x: p.x + quanto, y: p.y + quanto }
}

fn main() {
    var ana = Usuario { nome: "Ana", idade: 20, casa: Ponto { x: 1, y: 2 }, apelido: none }
    print(ana)
    print(ana.nome)

    ana.idade = ana.idade + 1
    ana.casa.x = 10
    print("{ana.nome} tem {ana.idade} anos e mora em {ana.casa}")

    print(mover(Ponto { x: 0, y: 0 }, 5))
}
```

- Todos os campos precisam ser preenchidos ao criar. Para algo que pode faltar, use um opcional (`str?`) com `none`.
- Para mudar um campo, a variável precisa ser `var`.
- Structs podem ter listas, mapas, outras structs, opcionais e funções como campos.
- `print` mostra a struct inteira, o que ajuda muito a depurar.
