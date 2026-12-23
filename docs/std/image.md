<!-- description: jabu/image: abrir PNG, JPG, BMP e GIF, ler e mudar pixels, redimensionar, cortar e salvar, sem instalar nada. -->
# jabu/image: abrir, mudar e salvar imagens

```
import jabu/image
```

Abre PNG, JPG, BMP, GIF (o primeiro quadro), TGA e PNM, e salva em PNG, JPG e BMP. Vem dentro da Jabu, então não precisa instalar nada, e só entra no seu programa se você der `import`.

## Abrindo uma imagem

```jabu
import jabu/image

fn main() {
    let foto = image.load("foto.png") catch e {
        print(e)
        return
    }
    print("{foto.width} x {foto.height}")

    let cor = foto.pixel(0, 0)
    print("vermelho {cor.r}, verde {cor.g}, azul {cor.b}")
    print(cor.hex())
}
```

O `(0, 0)` é o canto de cima à esquerda. Cada cor é um `image.Color` com `r`, `g`, `b` e `a` (o quanto ela é opaca), de 0 a 255. Fora da imagem, `pixel` dá uma cor transparente em vez de quebrar.

## Cores

| Função | O que faz |
|---|---|
| `image.rgb(r, g, b)` | uma cor a partir de vermelho, verde e azul |
| `image.from_hex("#ff8800")` | uma cor a partir do hex, ou `none` se não for cor. Aceita `"#f80"` também |
| `cor.hex()` | a cor como `"#ff8800"` (com mais dois dígitos se não for opaca) |
| `foto.average()` | a cor média da imagem inteira |

## Mudando o tamanho

```jabu
import jabu/image

fn main() {
    let foto = image.load("foto.jpg") catch e {
        print(e)
        return
    }
    foto.fit(300).save("miniatura.jpg") catch e { print(e) }
}
```

| Função | O que faz |
|---|---|
| `foto.fit(300)` | diminui até o lado maior ter no máximo 300 pixels, sem deformar |
| `foto.resize(800, 600)` | muda pra esse tamanho exato |
| `foto.crop(x, y, largura, altura)` | um pedaço da imagem |
| `foto.copy()` | uma cópia com os pixels dela |

Pra diminuir, a Jabu junta os pixels tirando a média das cores, então a miniatura fica lisa, sem serrilhado.

## Pegando as cores de uma imagem

`foto.pixels()` dá a lista de todas as cores, linha por linha. Numa foto grande isso é uma lista enorme: diminua antes com `fit`, que pra saber as cores principais 100 pixels de lado já bastam.

```jabu
import jabu/image

fn main() {
    let foto = image.load("foto.jpg") catch e {
        print(e)
        return
    }
    // conta as cores, arredondando cada uma pra não separar tons quase iguais
    var contagem: {str: int} = {}
    for cor in foto.fit(100).pixels() {
        let perto = image.rgb(cor.r / 32 * 32, cor.g / 32 * 32, cor.b / 32 * 32).hex()
        contagem[perto] = (contagem.get(perto) ?? 0) + 1
    }
    for cor, quantas in contagem {
        if quantas > 300 {
            print("{cor}: {quantas} pixels")
        }
    }
}
```

## Desenhando e salvando

```jabu
import jabu/image

fn main() {
    let quadro = image.new(100, 100, image.rgb(255, 255, 255)) catch e {
        print(e)
        return
    }
    for i in 0 to 99 {
        quadro.set(i, i, image.rgb(122, 60, 224))
    }
    quadro.save("diagonal.png") catch e { print(e) }
}
```

O `set` muda a própria imagem, sem criar outra. Se precisar da original também, faça `foto.copy()` antes.

O `save` escolhe o formato pelo fim do nome: `.png`, `.jpg` ou `.bmp`. O JPG sai com qualidade 90. Pra escolher, use `foto.save_jpg("foto.jpg", 70)`, de 1 (arquivo pequeno) a 100 (melhor imagem).

## Tudo do jabu/image

| Função | O que faz |
|---|---|
| `image.load(caminho)` | abre a imagem |
| `image.new(largura, altura, cor)` | uma imagem nova, toda de uma cor |
| `foto.width`, `foto.height` | o tamanho, em pixels |
| `foto.pixel(x, y)` | a cor de um pixel |
| `foto.set(x, y, cor)` | pinta um pixel |
| `foto.pixels()` | todas as cores, linha por linha |
| `foto.fit(tamanho)` | diminui sem deformar |
| `foto.resize(largura, altura)` | muda pra esse tamanho |
| `foto.crop(x, y, largura, altura)` | um pedaço |
| `foto.copy()` | uma cópia |
| `foto.average()` | a cor média |
| `foto.save(caminho)` | salva em PNG, JPG ou BMP |
| `foto.save_jpg(caminho, qualidade)` | salva em JPG com essa qualidade |
| `image.rgb(r, g, b)` | uma cor |
| `image.from_hex(texto)` | uma cor a partir do hex |
| `cor.hex()` | a cor em hex |

Quem abre e salva os arquivos por dentro é o [stb_image](https://github.com/nothings/stb), de Sean Barrett, que é de domínio público.
