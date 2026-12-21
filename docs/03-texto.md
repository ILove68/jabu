# Texto

## Colocando valores dentro do texto

Qualquer coisa entre `{ }` dentro das aspas vira texto:

```jabu
fn main() {
    let nome = "Ana"
    let idade = 20
    print("{nome} tem {idade} anos")
    print("ano que vem: {idade + 1}")
    print("gritando: {nome.upper()}")
}
```

Se você quiser escrever as chaves de verdade, coloca uma barra antes: `\{` e `\}`. Isso aparece bastante quando você monta JSON na mão.

## Caracteres especiais

| Escreva | Pra ter |
|---|---|
| `\n` | uma linha nova |
| `\t` | um tab |
| `\"` | aspas |
| `\\` | uma barra |
| `\{` `\}` | chaves |
| `\u{e9}` | um caractere pelo código (`é`) |
| `\e` | o começo de uma cor no terminal |

```jabu
fn main() {
    print("linha 1\nlinha 2")
    print("JSON: \{\"ok\": true\}")
    print("\e[32mverde\e[0m")
}
```

## Tamanho

`.length` conta os caracteres, então acento e emoji contam como um só:

```jabu
fn main() {
    print("olá".length)   // 3
}
```

## Tudo que dá pra fazer com texto

| Método | O que faz | Exemplo |
|---|---|---|
| `.upper()` | maiúsculas | `"abc".upper()` dá `"ABC"` |
| `.lower()` | minúsculas | `"ABC".lower()` dá `"abc"` |
| `.trim()` | tira os espaços das pontas | `" oi ".trim()` dá `"oi"` |
| `.has(t)` | tem esse pedaço? | `"banana".has("nan")` dá `true` |
| `.starts_with(t)` | começa com? | `"foto.png".starts_with("foto")` |
| `.ends_with(t)` | termina com? | `"foto.png".ends_with(".png")` |
| `.index_of(t)` | onde está | `"banana".index_of("na")` dá `2` |
| `.slice(a, b)` | um pedaço, do `a` até antes do `b` | `"jabuticaba".slice(0, 4)` dá `"jabu"` |
| `.replace(a, b)` | troca todo `a` por `b` | `"a-b".replace("-", "+")` |
| `.repeat(n)` | repete | `"ab".repeat(3)` dá `"ababab"` |
| `.split(sep)` | quebra numa lista | `"a,b".split(",")` dá `["a", "b"]` |
| `.chars()` | lista de caracteres | `"olá".chars()` |
| `.to_int()` | vira número | `"42".to_int()` |
| `.bytes` | tamanho em bytes | `"olá".bytes` dá `4` |

E pra lista de textos tem o `.join`, que faz o contrário do `split`: `["a", "b"].join("-")` dá `"a-b"`.

## Um exemplo usando vários

```jabu
fn main() {
    let frase = "Jabu é rápida e simples"

    let palavras = frase.split(" ")
    print(palavras.length)          // 5
    print(palavras.join("_"))       // Jabu_é_rápida_e_simples

    print(frase.slice(0, 4))        // Jabu
    print(frase.replace("simples", "bonita"))

    if frase.starts_with("Jabu") {
        print("começa com Jabu")
    }
}
```

## Texto que vira número

`to_int` pode falhar, porque nem todo texto é um número. Por isso você diz o que fazer se der errado:

```jabu
fn main() {
    let a = "123".to_int() catch 0
    print(a + 1)    // 124

    let b = "12a".to_int() catch 0
    print(b)        // 0, porque "12a" não é número
}
```

O `catch` é explicado direitinho em [Opcionais e erros](08-opcionais-e-erros.md).

O `index_of` também pode não achar nada, então ele devolve um opcional. O `?? -1` quer dizer "se não achar, usa -1":

```jabu
fn main() {
    print("banana".index_of("na") ?? -1)   // 2
    print("banana".index_of("x") ?? -1)    // -1
}
```
