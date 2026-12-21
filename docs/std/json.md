# std/json: ler e escrever JSON

```
import "std/json"
```

Todo valor JSON é um `json.Value`. O campo `kind` diz o que ele é:
`"null"`, `"bool"`, `"number"`, `"string"`, `"array"` ou `"object"`.

## Criando

| Função | Cria |
|---|---|
| `json.null()` | `null` |
| `json.boolean(b)` | `true` / `false` |
| `json.num(n)` | um número inteiro |
| `json.str(t)` | um texto |
| `json.array()` | `[]` |
| `json.object()` | `{}` |
| `json.from_map(m)` | um objeto a partir de `{str: str}` |
| `json.from_list(l)` | um array a partir de `[str]` |

## Mudando

As funções devolvem o valor novo, então guarde de volta numa `var`:

| Função | O que faz |
|---|---|
| `json.set(obj, chave, valor)` | coloca ou troca um campo |
| `json.remove(obj, chave)` | tira um campo |
| `json.push(arr, valor)` | coloca no fim do array |

## Lendo

| Função | Devolve |
|---|---|
| `json.parse(texto)` | `json.Value ! str`: o erro diz o que está errado e onde |
| `json.get(obj, chave)` | `json.Value?` |
| `json.at(arr, i)` | `json.Value?` |
| `json.text(obj, chave)` | `str?` se o campo for texto |
| `json.int(obj, chave)` | `int?` se o campo for número |
| `json.bool(obj, chave)` | `bool?` se o campo for booleano |
| `json.keys(obj)` | `[str]` na ordem do texto |
| `json.encode(valor)` | o texto JSON |
| `json.quote(texto)` | o texto entre aspas, com escapes |

## Exemplo: montando uma resposta

```jabu
import "std/json"

fn main() {
    var user = json.object()
    user = json.set(user, "nome", json.str("Ana"))
    user = json.set(user, "idade", json.num(20))
    user = json.set(user, "admin", json.boolean(false))

    var tags = json.array()
    tags = json.push(tags, json.str("jabu"))
    tags = json.push(tags, json.str("dev"))
    user = json.set(user, "tags", tags)

    print(json.encode(user))
    // {"nome":"Ana","idade":20,"admin":false,"tags":["jabu","dev"]}
}
```

## Exemplo: lendo o que chegou

```jabu
import "std/json"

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

    for chave in json.keys(dados) {
        print(chave)
    }
}
```

Lembre: dentro de um texto da Jabu, `{` abre interpolação. Para escrever JSON à mão, use `\{` e `\}`.

## Limites desta versão

- Números são inteiros (`int`). Um número com casas decimais, como `3.14`, vira `3` em `json.int`,
  mas o texto original fica guardado e sai igual no `json.encode`.
