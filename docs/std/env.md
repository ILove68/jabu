# std/env: ambiente e argumentos

```
import "std/env"
```

| Função | Devolve | O que faz |
|---|---|---|
| `env.get(nome)` | `str?` | uma variável de ambiente, ou `none` |
| `env.args()` | `[str]` | os argumentos do programa (sem o nome dele) |

Com `jabu run app.jabu a b`, `env.args()` é `["a", "b"]`. O mesmo vale para o executável de `jabu build`.

## Exemplo: porta e token

```jabu
import "std/env"

fn main() {
    let porta = (env.get("PORT") ?? "8080").to_int() catch 8080
    print("porta {porta}")

    if let token = env.get("DISCORD_TOKEN") {
        print("token com {token.length} caracteres")
    } else {
        print("defina DISCORD_TOKEN")
    }
}
```

## Exemplo: uma ferramenta de linha de comando

```jabu
import "std/env"

fn main() {
    let args = env.args()
    if args.length == 0 {
        print("uso: somar 1 2 3")
        return
    }
    var total = 0
    for a in args {
        let n = a.to_int() catch e {
            print(e)
            return
        }
        total = total + n
    }
    print(total)
}
```

Nunca coloque tokens e senhas no código: leia de uma variável de ambiente.
