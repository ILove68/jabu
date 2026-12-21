# jabu/env: variáveis de ambiente e argumentos

```
import jabu/env
```

| Função | O que faz |
|---|---|
| `env.get(nome)` | o valor de uma variável de ambiente, ou `none` |
| `env.args()` | o que foi escrito depois do nome do programa |

## Variáveis de ambiente

São configurações que ficam fora do código, como a porta de um servidor ou o token de um bot. É o jeito certo de guardar senha e token: nunca escreva isso direto no código.

```jabu
import jabu/env

fn main() {
    let porta = env.get("PORT") ?? "8080"
    print("porta {porta}")

    if let token = env.get("DISCORD_TOKEN") {
        print("tenho um token com {token.length} caracteres")
    } else {
        print("faltou o DISCORD_TOKEN")
    }
}
```

## Argumentos

Com `jabu run soma.jabu 1 2 3`, o `env.args()` é `["1", "2", "3"]`:

```jabu
import jabu/env

fn main() {
    let numeros = env.args()
    if numeros.length == 0 {
        print("use assim: jabu run soma.jabu 1 2 3")
        return
    }
    var total = 0
    for texto in numeros {
        total = total + (texto.to_int() catch 0)
    }
    print(total)
}
```

Funciona do mesmo jeito com o executável do `jabu build`: `./build/soma 1 2 3`.
