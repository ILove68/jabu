# jabu/json: ler e montar JSON

```
import jabu/json
```

JSON é o formato que quase toda API usa pra mandar e receber dados. Aqui todo valor JSON é um `json.Value`.

## Montando

```jabu
import jabu/json

fn main() {
    var usuario = json.object()
    usuario = json.set(usuario, "nome", json.str("Ana"))
    usuario = json.set(usuario, "idade", json.num(20))
    usuario = json.set(usuario, "admin", json.boolean(false))

    var tags = json.array()
    tags = json.push(tags, json.str("jabu"))
    tags = json.push(tags, json.str("dev"))
    usuario = json.set(usuario, "tags", tags)

    print(json.encode(usuario))
    // {"nome":"Ana","idade":20,"admin":false,"tags":["jabu","dev"]}
}
```

`set` e `push` devolvem o valor já mudado, por isso o `usuario = json.set(usuario, ...)`.

## Lendo

```jabu
import jabu/json

fn main() {
    let texto = "\{\"nome\": \"Bia\", \"idade\": 25, \"cidade\": \{\"nome\": \"Recife\"\}\}"

    let dados = json.parse(texto) catch e {
        print("JSON inválido: {e}")
        return
    }

    let nome = json.text(dados, "nome") ?? "sem nome"
    let idade = json.int(dados, "idade") ?? 0
    print("{nome} tem {idade} anos")

    if let cidade = json.get(dados, "cidade") {
        print("mora em {json.text(cidade, "nome") ?? "?"}")
    }
}
```

Os campos podem não existir, por isso `text`, `int` e `get` devolvem opcionais e você completa com `??`.

Se o JSON estiver quebrado, o erro diz o que está errado e em que posição. Por exemplo: `the key 'a' has no value (position 6)`.

Dentro das aspas da Jabu, `{` abre a interpolação. Pra escrever JSON na mão você usa `\{` e `\}`, como no exemplo. Normalmente o JSON vem de fora (de um arquivo ou de uma requisição), então isso quase não aparece.

## Tudo do jabu/json

**Criar:**

| | |
|---|---|
| `json.object()` | `{}` |
| `json.array()` | `[]` |
| `json.str(t)` | um texto |
| `json.num(n)` | um número |
| `json.boolean(b)` | `true` ou `false` |
| `json.null()` | `null` |
| `json.from_map(m)` | um objeto a partir de um `{str: str}` |
| `json.from_list(l)` | um array a partir de um `[str]` |

**Mudar:**

| | |
|---|---|
| `json.set(obj, chave, valor)` | coloca ou troca um campo |
| `json.remove(obj, chave)` | tira um campo |
| `json.push(arr, valor)` | coloca no fim do array |

**Ler:**

| | |
|---|---|
| `json.parse(texto)` | transforma o texto em `json.Value` (pode falhar) |
| `json.encode(valor)` | transforma em texto |
| `json.get(obj, chave)` | um campo, como `json.Value?` |
| `json.at(arr, i)` | um item do array, como `json.Value?` |
| `json.text(obj, chave)` | o campo como `str?` |
| `json.int(obj, chave)` | o campo como `int?` |
| `json.bool(obj, chave)` | o campo como `bool?` |
| `json.keys(obj)` | os nomes dos campos |

Por enquanto os números são inteiros. Um `3.14` vira `3` no `json.int`, mas sai certinho de volta no `encode`.
