# Começando

## Instalar

**Windows** (PowerShell):

```
irm https://jabu.vinipires.dev/install.ps1 | iex
```

**Linux**:

```
curl -fsSL https://jabu.vinipires.dev/install.sh | sh
```

Confira com `jabu version`. Para atualizar depois, use `jabu update`.

## O primeiro programa

Crie `ola.jabu`:

```jabu
fn main() {
    print("Olá, mundo!")
}
```

E rode:

```
jabu run ola.jabu
```

Todo programa começa pela função `main`. Código solto fora de uma função não é permitido.

## Lendo do teclado

```jabu
fn main() {
    let nome = input("Qual seu nome? ").trim()
    print("Prazer, {nome}!")
}
```

## Os comandos

| Comando | O que faz |
|---|---|
| `jabu run app.jabu` | compila e roda. O que vier depois vai para o programa: `jabu run app.jabu a b` |
| `jabu build app.jabu` | gera o executável em `build/` |
| `jabu check app.jabu` | só procura erros, sem compilar |
| `jabu c app.jabu` | mostra o C gerado |
| `jabu init` | cria um projeto com `jabu.json` e `main.jabu` |
| `jabu install nome` | instala um pacote do registro |
| `jabu remove nome` | remove um pacote |
| `jabu update` | atualiza a Jabu |
| `jabu version` | mostra a versão e avisa se tem uma nova |

## Comentários

```jabu
// comentário até o fim da linha
fn main() {
    print(1) // também aqui
}
```

## Como a Jabu roda

A Jabu compila o seu código para C e depois para um executável nativo, usando o gcc, o cc ou
o TinyCC (que já vem junto no Windows). O resultado é um programa rápido que não precisa da Jabu
instalada para rodar.
