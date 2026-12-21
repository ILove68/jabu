# Texto

Um `str` é texto em UTF-8. `.length` conta caracteres (então `"olá"` tem 3), e `.bytes` conta bytes.

## Interpolação

Qualquer valor entre `{ }` dentro de um texto vira texto:

```jabu
fn main() {
    let nome = "Ana"
    let idade = 20
    print("{nome} tem {idade} anos, ano que vem terá {idade + 1}")
    print("maiúsculo: {nome.upper()}")
}
```

## Escapes

| Escape | Resultado |
|---|---|
| `\n` | nova linha |
| `\t` | tab |
| `\r` | retorno |
| `\"` | aspas |
| `\\` | barra |
| `\{` e `\}` | chaves de verdade (sem interpolação) |
| `\e` | ESC, para cores no terminal |
| `\u{e9}` | um caractere pelo código (`é`) |

```jabu
fn main() {
    print("linha 1\nlinha 2")
    print("JSON: \{\"ok\": true\}")
    print("\e[32mverde\e[0m")
    print("caf\u{e9}")
}
```

## Propriedades e métodos

| Método | Devolve | Exemplo |
|---|---|---|
| `.length` | `int` | `"olá".length` → `3` |
| `.bytes` | `int` | `"olá".bytes` → `4` |
| `.upper()` | `str` | `"abc".upper()` → `"ABC"` |
| `.lower()` | `str` | `"ABC".lower()` → `"abc"` |
| `.trim()` | `str` | `"  oi ".trim()` → `"oi"` |
| `.has(t)` | `bool` | `"banana".has("nan")` → `true` |
| `.starts_with(t)` | `bool` | `"jabu.dev".starts_with("jabu")` → `true` |
| `.ends_with(t)` | `bool` | `"foto.png".ends_with(".png")` → `true` |
| `.index_of(t)` | `int?` | `"banana".index_of("na")` → `2`, ou `none` |
| `.slice(a, b)` | `str` | `"jabuticaba".slice(0, 4)` → `"jabu"` |
| `.replace(a, b)` | `str` | `"a-b-c".replace("-", "+")` → `"a+b+c"` |
| `.repeat(n)` | `str` | `"ab".repeat(3)` → `"ababab"` |
| `.split(sep)` | `[str]` | `"a,b".split(",")` → `["a", "b"]` |
| `.chars()` | `[str]` | `"olá".chars()` → `["o", "l", "á"]` |
| `.to_int()` | `int ! str` | `"42".to_int()` → `42`, ou um erro |

E nas listas de texto: `.join(sep)`, `["a", "b"].join("-")` → `"a-b"`.

`slice` e `index_of` contam caracteres, não bytes, então funcionam com acentos e emoji.

```jabu
fn main() {
    let frase = "Jabu é rápida e simples"

    let palavras = frase.split(" ")
    print(palavras.length)              // 5
    print(palavras.join("_"))           // Jabu_é_rápida_e_simples

    print(frase.slice(0, 4))            // Jabu
    print(frase.index_of("rápida") ?? -1)   // 7
    print(frase.replace("simples", "bonita"))

    if frase.starts_with("Jabu") {
        print("começa com Jabu")
    }

    let numero = "123".to_int() catch 0
    print(numero + 1)                   // 124

    let ruim = "12a".to_int() catch e {
        print(e)                        // '12a' is not a whole number
        return
    }
    print(ruim)
}
```
