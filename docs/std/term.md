# jabu/term: o terminal tecla a tecla

```
import jabu/term
```

Normalmente o terminal espera a pessoa apertar Enter pra entregar a linha inteira (é assim que o `input()` funciona). O `jabu/term` liga o modo tecla a tecla: cada tecla chega na hora, inclusive as setas, e nada aparece na tela sozinho. Serve pra menus, jogos, editores e interfaces no estilo do Ink.

| Função | O que faz |
|---|---|
| `term.start()` | liga o modo tecla a tecla e esconde o cursor |
| `term.stop()` | volta o terminal ao normal |
| `term.wait_key()` | espera a próxima tecla |
| `term.key(ms)` | espera até `ms` milissegundos e devolve a tecla, ou `none` |
| `term.capture_ctrl_c()` | faz o Ctrl+C chegar como tecla, em vez de fechar o programa |
| `term.width()` / `term.height()` | colunas e linhas do terminal |
| `term.write(texto)` | escreve sem pular linha |
| `term.clear()` | limpa a tela |
| `term.clear_line()` | limpa a linha do cursor |
| `term.move(coluna, linha)` | leva o cursor pra um lugar, contando do 0 |
| `term.cursor(visivel)` | mostra ou esconde o cursor |
| `term.color(texto, cor)` | o texto colorido |
| `term.background(texto, cor)` | o texto com fundo colorido |
| `term.bold(texto)`, `term.dim(texto)`, `term.underline(texto)` | negrito, apagado e sublinhado |
| `term.is_terminal()` | se o programa está rodando num terminal de verdade |

## Um menu com as setas

```jabu
import jabu/term

fn main() {
    let opcoes = ["Jogar", "Opções", "Sair"]
    var escolhido = 0

    term.start()
    while true {
        term.clear()
        for i, opcao in opcoes {
            if i == escolhido {
                print(term.color("> {opcao}", "green"))
            } else {
                print("  {opcao}")
            }
        }

        let tecla = term.wait_key()
        if tecla == "up" and escolhido > 0 {
            escolhido = escolhido - 1
        }
        if tecla == "down" and escolhido < opcoes.length - 1 {
            escolhido = escolhido + 1
        }
        if tecla == "enter" {
            break
        }
    }
    term.stop()

    print("você escolheu {opcoes[escolhido]}")
}
```

## As teclas

O `wait_key` e o `key` devolvem o nome da tecla:

- setas: `"up"`, `"down"`, `"left"`, `"right"`
- `"enter"`, `"space"`, `"tab"`, `"shift+tab"`, `"backspace"`, `"delete"`, `"escape"`
- `"home"`, `"end"`, `"page_up"`, `"page_down"`
- Ctrl com letra: `"ctrl+a"`, `"ctrl+s"`...
- qualquer outra: o próprio caractere, como `"a"`, `"A"`, `"ç"` ou `"😀"`

## Animação e jogo: o `key` com tempo

O `wait_key` para o programa até alguém apertar uma tecla. Pra algo que se mexe sozinho, use o `key`, que espera no máximo o tempo que você der:

```jabu
import jabu/term

fn main() {
    term.start()
    var x = 0
    while x < 40 {
        term.clear()
        term.write(" ".repeat(x) + "🟣")
        let tecla = term.key(50) ?? ""   // 50 ms por quadro
        if tecla == "q" {
            break
        }
        x = x + 1
    }
    term.stop()
}
```

## Cores

```jabu
import jabu/term

fn main() {
    print(term.color("tudo certo", "green"))
    print(term.color("cuidado", "yellow") + " " + term.bold("importante"))
    print(term.color("cor da Jabu", "#A66CFF"))
    print(term.background(" fundo ", "blue"))
}
```

Cores pelo nome: `black`, `red`, `green`, `yellow`, `blue`, `magenta`, `cyan`, `white` e `gray`. Ou qualquer cor com `#` e o código, como `"#ff8a3d"`. Uma cor que a Jabu não conhece deixa o texto como está.

As cores funcionam mesmo sem o `term.start()`.

## Ctrl+C e o terminal de volta

Com o `term.start()`, o Ctrl+C continua fechando o programa. Se você quer tratar ele (pra perguntar "quer mesmo sair?", por exemplo), chame `term.capture_ctrl_c()`, e aí ele chega no `wait_key` como `"ctrl+c"`.

Você não precisa se preocupar em deixar o terminal quebrado: quando o programa termina, de qualquer jeito (no fim do `main`, com erro ou com Ctrl+C), a Jabu volta o terminal ao normal sozinha. O `term.stop()` é pra quando você quer voltar ao normal antes de terminar.

## Teclas vindas de um arquivo

Se a entrada do programa não é um terminal (`jabu run jogo.jabu < teclas.txt`), as teclas são lidas do arquivo, do mesmo jeito. Quando o arquivo acaba, a tecla é `"eof"`. Isso ajuda a testar o programa sem apertar tecla nenhuma.
