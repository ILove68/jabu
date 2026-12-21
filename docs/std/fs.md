# jabu/fs: arquivos e pastas

```
import jabu/fs
```

## Lendo e escrevendo

```jabu
import jabu/fs

fn main() {
    fs.write("notas.txt", "comprar pão\n") catch e {
        print(e)
        return
    }
    fs.append("notas.txt", "estudar Jabu\n") catch e {
        print(e)
        return
    }

    let texto = fs.read("notas.txt") catch ""
    print(texto)
}
```

`write` troca o conteúdo do arquivo (e cria se não existir). `append` coloca no fim. `read` devolve tudo como texto.

Tudo isso pode falhar: o arquivo pode não existir, a pasta pode não ter permissão. Por isso você sempre trata com `catch` ou `?`. A mensagem do erro diz qual arquivo e o motivo.

## Pastas

```jabu
import jabu/fs

fn main() {
    fs.make_folder("fotos/2026") catch e {
        print(e)
        return
    }

    let nomes = fs.list(".") catch []
    for nome in nomes {
        if fs.is_folder(nome) {
            print("pasta: {nome}")
        } else {
            print("arquivo: {nome}")
        }
    }
}
```

`make_folder` cria as pastas que faltarem no caminho, e não reclama se já existir. `list` devolve os nomes em ordem alfabética.

## Tudo do jabu/fs

| Função | O que faz |
|---|---|
| `fs.read(caminho)` | lê o arquivo inteiro |
| `fs.write(caminho, texto)` | escreve, trocando o que tinha |
| `fs.append(caminho, texto)` | escreve no fim |
| `fs.remove(caminho)` | apaga o arquivo |
| `fs.exists(caminho)` | tem arquivo ou pasta ali? |
| `fs.is_folder(caminho)` | é uma pasta? |
| `fs.make_folder(caminho)` | cria a pasta |
| `fs.list(pasta)` | os nomes dentro da pasta |

`exists` e `is_folder` nunca falham, só dizem `true` ou `false`. As outras podem falhar.

Por enquanto o `read` lê texto. Arquivo binário, como imagem, ainda não dá.
