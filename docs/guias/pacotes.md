# Criando um pacote

Um pacote é um repositório público no GitHub com um `jabu.json` e um `.jabu` principal.
O passo a passo completo, com o que a verificação automática confere, está no
[README do registro](https://github.com/jabulang/packages).

## 1. O repositório

```
jabu init
```

Deixe o `jabu.json` assim:

```
{
  "name": "saudacao",
  "version": "0.1.0",
  "main": "saudacao.jabu",
  "dependencies": {}
}
```

- `name`: de 2 a 32 caracteres, só `a-z`, `0-9` e `_`, começando com letra. É o nome do `import`.
- `main`: o arquivo que o `import saudacao` abre.

`saudacao.jabu`. Só o que tem `pub` pode ser usado por quem instala:

```
pub fn ola(nome: str): str {
    return "Olá, {nome}!"
}

pub fn hello(nome: str): str {
    return "Hello, {nome}!"
}
```

Testes são opcionais: cada `tests/x.jabu` com um `tests/x.out` contendo a saída esperada.

Confira com `jabu check saudacao.jabu`, faça o commit e o push, e copie o hash com `git rev-parse HEAD`.

## 2. O manifest no registro

Num fork de [jabulang/packages](https://github.com/jabulang/packages), crie
`packages/saudacao/manifest.json`:

```
{
  "name": "saudacao",
  "description": "Saudações em vários idiomas",
  "authors": [
    { "name": "Seu Nome", "github": "seu-usuario" }
  ],
  "license": "MIT",
  "repository": "https://github.com/seu-usuario/saudacao",
  "keywords": ["texto"],
  "versions": [
    { "version": "0.1.0", "commit": "o hash completo, com 40 caracteres" }
  ]
}
```

Abra o pull request. Quando ele entrar:

```
jabu install saudacao
```

```
import saudacao

fn main() {
    print(saudacao.ola("Ana"))
}
```

Para uma versão nova, adicione mais um item em `versions` com o commit novo.

## Dicas

- Use a std à vontade (`std/http`, `std/json`...). Ela já vem dentro da Jabu.
- Erros que quem usa precisa tratar devem aparecer no tipo (`! str`), não num `print`.
- Coloque exemplos no README, que é a primeira coisa que as pessoas leem.
