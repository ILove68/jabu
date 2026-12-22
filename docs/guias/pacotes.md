# Criando um pacote

Um pacote é um repositório no GitHub com código Jabu que outras pessoas podem instalar com `jabu install`.

## 1. O código

Cria uma pasta e começa o projeto:

```
mkdir saudacao
cd saudacao
jabu init
```

Escreve o `saudacao.jabu`. O que tiver `pub` é o que quem instalar vai poder usar:

```
pub fn ola(nome: str): str {
    return "Olá, {nome}!"
}

pub fn hello(nome: str): str {
    return "Hello, {nome}!"
}
```

E deixa o `jabu.json` assim:

```
{
  "name": "saudacao",
  "version": "0.1.0",
  "main": "saudacao.jabu",
  "dependencies": {}
}
```

O `name` usa só letras minúsculas, números e `_`, de 2 a 32 caracteres. É o nome que as pessoas vão escrever no `import`.

Confere se está tudo certo com `jabu check saudacao.jabu`, sobe pro GitHub e copia o código do commit com `git rev-parse HEAD`.

## 2. Publicando

Faz um fork do [jabulang/packages](https://github.com/jabulang/packages) e cria o arquivo `packages/saudacao/manifest.json`:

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
    { "version": "0.1.0", "commit": "o código de 40 caracteres do commit" }
  ]
}
```

Abre o pull request. Uma verificação automática confere o arquivo e baixa o seu código. Depois que o PR entrar, qualquer pessoa pode fazer:

```
jabu install saudacao
```

```
import saudacao

fn main() {
    print(saudacao.ola("Ana"))
}
```

Quando lançar uma versão nova, adiciona mais uma linha em `versions` com o commit novo.

Depois que o pull request é aceito, o pacote aparece sozinho em [jabu.vinipires.dev/marketplace](https://jabu.vinipires.dev/marketplace/), com uma página só dele, com o comando de instalar e o README. Pode levar até meia hora.

## Foto do pacote

Pra ter uma foto no marketplace, coloca uma imagem no repositório e diz qual é no `jabu.json`:

```
"icon": "icon.png"
```

Pode ser `.png`, `.jpg`, `.gif`, `.webp` ou `.svg`, de até 1 MB, e quadrada fica melhor. Também vale um endereço `https://`. Sem `icon`, o pacote aparece sem foto.

## Templates: projetos prontos pra começar

Um pacote pode trazer projetos prontos, pra quem vai começar do zero. Cada template é uma pasta do repositório com um projeto inteiro dentro: `main.jabu`, `jabu.json`, o que precisar. No `jabu.json` do pacote:

```
"templates": {
  "bot": "./templates/bot/",
  "api": "./templates/api/"
}
```

Aí qualquer pessoa começa um projeto assim:

```
jabu init saudacao:bot meu-bot
```

A Jabu baixa o pacote, copia a pasta do template pra `meu-bot`, troca o `name` do `jabu.json` pelo nome da pasta e instala os pacotes que o template usa. Sem o `:bot`, ela usa o primeiro template da lista. Os templates aparecem na página do pacote no marketplace.

## Dicas

- Se algo pode dar errado, mostra no tipo (`! str`) em vez de só dar `print`. Assim quem usa decide o que fazer.
- Coloca exemplos no README, que é a primeira coisa que as pessoas leem. Ele vira a página do pacote no marketplace, e os blocos de código com ` ```jabu ` ganham cor.
