<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/banner-escuro.png">
  <img alt="Jabu" src="assets/banner-claro.png" width="100%">
</picture>

[![Release](https://img.shields.io/github/v/release/jabulang/jabu?color=7A3CE0)](https://github.com/jabulang/jabu/releases)
[![License](https://img.shields.io/github/license/jabulang/jabu?color=2BD67B)](LICENSE)
[![Discord](https://img.shields.io/discord/1584264073011527691?color=B48CFF&label=discord)](https://discord.gg/EQHv5rhUmX)

</div>

**Nativa por natureza.** Uma linguagem de programação compilada, simples e rápida.

**Português** · [English](README.en.md)

```
fn main() {
    let name = input("Qual seu nome? ").trim()
    print("Olá, {name}! Seu nome tem {name.length} letras.")

    for i in 1 to 3 {
        print("volta {i}")
    }

    print(double(21))
}

fn double(x: int): int {
    return x * 2
}
```

> [!WARNING]
> A Jabu está no começo (versão 0.4). A linguagem ainda vai mudar bastante.

## Por que Jabu?

- **Rápida:** vira um programa nativo, sem precisar de Node ou Python instalados.
- **Erros antes de rodar:** tipos e nomes são conferidos ao compilar, com a linha do problema.
- **Segura com números:** se uma conta estoura o limite, o programa para em vez de dar um resultado errado.
- **Texto do jeito certo:** `"Antônio".length` é 7 e `"ação".upper()` é `"AÇÃO"`.

## Instalação

A Jabu roda no Windows e no Linux (x86-64).

### Windows

1. Baixe o `jabu-...-windows-x86_64.zip` em [Releases](https://github.com/jabulang/jabu/releases) e extraia.
2. Rode `.\jabu.exe run examples\hello.jabu` dentro da pasta extraída.

Não precisa instalar mais nada: o zip já traz um compilador C pequeno (TinyCC). Se você tiver o `gcc` instalado, a Jabu usa ele, e os programas ficam mais rápidos.

### Linux

Precisa de um compilador C, como o `gcc` (`sudo apt install build-essential`). Baixe o `jabu-...-linux-x86_64.tar.gz` em [Releases](https://github.com/jabulang/jabu/releases), ou compile o código:

```
git clone https://github.com/jabulang/jabu.git
cd jabu
make
sudo make install
```

## Uso

```
jabu run hello.jabu     # compila e roda
jabu build hello.jabu   # cria o executável em build/hello
jabu c hello.jabu       # mostra o código C gerado
jabu version            # mostra a versão
```

## O que já existe

| Recurso | Exemplo |
| --- | --- |
| Variáveis | `let nome = "Ana"` (fixa) e `var idade = 20` (muda) |
| Tipos | `int`, `bool`, `str` |
| Funções | `fn dobro(x: int): int { return x * 2 }` |
| Condições | `if`, `else if`, `else` |
| Repetição | `for i in 1 to 10`, `while`, `break`, `continue` |
| Structs | `struct User { name: str }` e `User { name: "Ana" }` |
| Listas | `[1, 2, 3]`, `[int]`, `xs[0]`, `.add()`, `.remove()`, `.has()`, `for x in xs` |
| Texto | `"Olá, {nome}!"`, `+`, `.length`, `.upper()`, `.lower()`, `.trim()`, `.has()` |
| Entrada e saída | `print(x)` e `input("pergunta")` |

Veja mais em [examples](examples).

## Desenvolvimento

```
make debug   # compila com checagens de memória
make test    # roda os testes
```

## Comunidade

Entre no [Discord](https://discord.gg/EQHv5rhUmX) para tirar dúvidas e acompanhar o desenvolvimento.

## Licença

[MIT](LICENSE)
