# Módulos e pacotes

## Dividindo em arquivos

Quando o programa cresce, você separa em arquivos. Cada arquivo `.jabu` é um módulo.

`matematica.jabu`:

```
pub fn dobro(x: int): int {
    return x * 2
}

pub struct Ponto {
    x: int
    y: int
}

fn segredo(): int {
    return 42
}
```

`main.jabu`, na mesma pasta:

```
import matematica

fn main() {
    print(matematica.dobro(4))
    let p = matematica.Ponto { x: 1, y: 2 }
    print(p)
}
```

Só o que tem `pub` pode ser usado de outro arquivo. O `segredo` ali fica só pro `matematica.jabu`.

Se uma struct ou função `pub` usa uma struct sem `pub` (num campo, num parâmetro ou no retorno), a Jabu avisa: quem importa o arquivo receberia um valor de um tipo que não consegue nem escrever. A solução é colocar `pub` na outra struct também.

O caminho é relativo ao arquivo que está importando, sem o `.jabu`:

```
import utils/texto
import "../compartilhado/config"
```

## Escolhendo o nome

Se o nome do módulo for grande, ou se dois módulos tiverem o mesmo nome, use `as`:

```
import utils/texto as t

fn main() {
    print(t.gritar("oi"))
}
```

## Pegando só algumas coisas

Com `:` depois do nome você escolhe o que quer, e usa direto, sem o nome do módulo na frente:

```
import matematica: dobro, Ponto

fn main() {
    print(dobro(4))
    let p = Ponto { x: 1, y: 2 }
}
```

Também dá pra dar outro nome pra cada coisa:

```
import matematica: dobro as duas_vezes
```

Nesse caso só o que você escolheu fica disponível. Se depois quiser `matematica.outra_coisa`, adiciona `outra_coisa` na lista ou faz o import normal também.

## A biblioteca padrão

Os módulos que começam com `jabu/` já vêm na Jabu, sem instalar nada:

```jabu
import jabu/time
import jabu/fs: exists

fn main() {
    let inicio = time.now()
    print(exists("main.jabu"))
    print("levou {time.since(inicio)} ms")
}
```

`std/` também funciona (`import std/http` é o mesmo que `import jabu/http`), pra quem está acostumado com outras linguagens.

São eles: [fs](std/fs.md), [time](std/time.md), [env](std/env.md), [json](std/json.md), [http](std/http.md) e [ws](std/ws.md).

## Pacotes da comunidade

Pacotes são módulos que outras pessoas publicaram. A lista fica em [jabulang/packages](https://github.com/jabulang/packages).

```
jabu init              # começa um projeto
jabu install logger    # instala o pacote
```

E usa igual a um arquivo seu:

```
import logger

fn main() {
    logger.info("servidor ligado")
}
```

A Jabu guarda os pacotes na pasta `jabu_modules` e anota no `jabu.json` quais o projeto usa. Quem baixar seu projeto roda `jabu install` e recebe todos.

Quer publicar o seu? Veja [Criando um pacote](guias/pacotes.md).
