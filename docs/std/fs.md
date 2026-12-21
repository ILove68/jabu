# std/fs: arquivos e pastas

```
import "std/fs"
```

| Função | Devolve | O que faz |
|---|---|---|
| `fs.read(caminho)` | `str ! str` | o arquivo inteiro como texto |
| `fs.write(caminho, texto)` | `! str` | escreve, trocando o que tinha. Cria o arquivo se não existir |
| `fs.append(caminho, texto)` | `! str` | escreve no fim do arquivo |
| `fs.remove(caminho)` | `! str` | apaga um arquivo |
| `fs.exists(caminho)` | `bool` | existe um arquivo ou pasta ali? |
| `fs.is_folder(caminho)` | `bool` | é uma pasta? |
| `fs.make_folder(caminho)` | `! str` | cria a pasta e as de cima que faltarem (como `mkdir -p`) |
| `fs.list(pasta)` | `[str] ! str` | nomes dentro da pasta, em ordem alfabética |

Os erros dizem o arquivo e o motivo, por exemplo `could not open dados.txt: No such file or directory`.

## Exemplo: um diário

```jabu
import "std/fs"
import "std/time"

fn main() {
    fs.make_folder("diario") catch e {
        print(e)
        return
    }

    let hoje = time.format(time.now()).slice(0, 10)
    let arquivo = "diario/{hoje}.txt"
    fs.append(arquivo, "- escrevi meu primeiro programa em Jabu\n") catch e {
        print("não consegui escrever: {e}")
        return
    }

    let paginas = fs.list("diario") catch []
    for pagina in paginas {
        let texto = fs.read("diario/{pagina}") catch ""
        print("{pagina}: {texto.split("\n").length - 1} linhas")
    }
}
```

## Exemplo: configuração com valor padrão

```jabu
import "std/fs"

fn ler_config(): str {
    if !fs.exists("config.txt") {
        return "padrão"
    }
    return fs.read("config.txt") catch "padrão"
}

fn main() {
    print(ler_config())
}
```
