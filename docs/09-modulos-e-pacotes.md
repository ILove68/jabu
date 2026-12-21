# Módulos e pacotes

## Seus arquivos

Cada arquivo `.jabu` é um módulo. Só o que tem `pub` pode ser usado de fora.

`geometria.jabu`:

```
pub struct Ponto {
    x: int
    y: int
}

pub fn origem(): Ponto {
    return Ponto { x: 0, y: 0 }
}

pub fn descrever(p: Ponto): str {
    return "({p.x}, {p.y}) a {distancia(p)} do centro"
}

// sem pub: só este arquivo enxerga
fn distancia(p: Ponto): int {
    return p.x + p.y
}
```

`main.jabu`:

```
import geometria
import textos/utilidades as util

fn main() {
    let p = geometria.Ponto { x: 3, y: 4 }
    print(geometria.descrever(p))
    print(util.gritar("oi"))
}
```

- O caminho é relativo ao arquivo que importa, sem o `.jabu`. As aspas são opcionais:
  `import "textos/utilidades"` e `import textos/utilidades` são a mesma coisa.
- O nome do módulo é a última parte do caminho. Com `as`, você escolhe outro nome.
- Cada módulo tem seus próprios nomes, então duas funções `gritar` em arquivos diferentes não brigam.
- Importar uma coisa sem `pub` dá um erro dizendo onde colocar o `pub`.

## A biblioteca padrão

Os módulos da std começam com `std/` e já vêm dentro da Jabu, sem instalar nada:

```jabu
import "std/fs"
import "std/time"

fn main() {
    let inicio = time.now()
    print(fs.exists("main.jabu"))
    print("levou {time.since(inicio)} ms")
}
```

São eles: [fs](std/fs.md), [time](std/time.md), [env](std/env.md), [json](std/json.md) e [http](std/http.md).

## Pacotes

Pacotes da comunidade ficam no registro [jabulang/packages](https://github.com/jabulang/packages).

```
jabu init                 # cria jabu.json e main.jabu
jabu install logger       # baixa para jabu_modules/ e anota no jabu.json
jabu remove logger
```

E no código:

```
import logger

fn main() {
    logger.info("servidor ligado")
}
```

`import "nome"` procura primeiro um arquivo seu com esse nome e depois `jabu_modules/nome`.
Para criar e publicar o seu, veja [Criando um pacote](guias/pacotes.md).
