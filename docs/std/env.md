# jabu/env: variáveis de ambiente, .env e argumentos

```
import jabu/env
```

| Função | O que faz |
|---|---|
| `env.get(nome)` | o valor de uma variável de ambiente, ou `none` |
| `env.mode()` | o ambiente em que o programa roda: o `JABU_ENV`, ou `"development"` |
| `env.load(caminho)` | lê mais um arquivo `.env`, além dos que já são lidos sozinhos |
| `env.args()` | o que foi escrito depois do nome do programa |

## Variáveis de ambiente

São configurações que ficam fora do código, como a porta de um servidor ou o token de um bot. É o jeito certo de guardar senha e token: nunca escreva isso direto no código.

```jabu
import jabu/env

fn main() {
    let porta = env.get("PORT") ?? "8080"
    print("porta {porta}")

    if let token = env.get("DISCORD_TOKEN") {
        print("tenho um token com {token.length} caracteres")
    } else {
        print("faltou o DISCORD_TOKEN")
    }
}
```

## Arquivo .env

Não precisa fazer nada: na primeira vez que você usa o `env.get`, a Jabu lê o `.env` da pasta onde você rodou o programa (a pasta do terminal, não a do arquivo `.jabu`).

```
# .env
DISCORD_TOKEN=seu-token-aqui
PORT=3000
NOME="Jabu Bot"
```

No `.env` funciona:

- `# comentário` numa linha sozinha, ou depois do valor com um espaço antes (`PORT=3000 # porta`)
- aspas duplas, onde `\n` vira quebra de linha: `MENSAGEM="oi\ntudo bem?"`
- aspas simples, que deixam tudo como está: `SENHA='a\nb#c'`
- `export` no começo da linha, pra usar o mesmo arquivo no terminal

**A variável de verdade sempre ganha do arquivo.** Se a hospedagem (a Discloud, por exemplo) ou o terminal já definiu `PORT`, o `.env` não troca. Assim o mesmo código roda no seu PC lendo o `.env` e no servidor lendo o painel.

Coloque o `.env` no `.gitignore`, porque ele costuma ter token e senha. O `jabu init` já faz isso.

## Development e production

O `JABU_ENV` diz em que ambiente o programa está. Se ninguém definir, é `"development"`. A Jabu lê os arquivos nesta ordem, e o primeiro que tiver a variável ganha:

1. a variável de verdade (sistema, terminal, painel da hospedagem)
2. `.env.<ambiente>.local`, como `.env.production.local`
3. `.env.local`
4. `.env.<ambiente>`, como `.env.production`
5. `.env`

Então dá pra deixar o que é comum no `.env` e trocar só o que muda:

```
# .env
PORT=3000
API_URL=http://localhost:3000

# .env.production
API_URL=https://api.meusite.com
```

```jabu
import jabu/env

fn main() {
    print("rodando em {env.mode()}")
    print(env.get("API_URL") ?? "sem API_URL")
}
```

```
jabu run app.jabu                      // development: http://localhost:3000
JABU_ENV=production jabu run app.jabu  // production: https://api.meusite.com
```

No Windows, no PowerShell, é `$env:JABU_ENV="production"; jabu run app.jabu`. Também dá pra escrever `JABU_ENV=production` dentro do próprio `.env`, que a Jabu entende.

Os `.local` servem pro que é só seu e não vai pro Git, como o seu token de teste.

## Outro arquivo

Se o arquivo tem outro nome ou está em outra pasta, use `env.load`:

```jabu
import jabu/env

fn main() {
    env.load("config/segredos.env") catch e {
        print("não deu pra ler: {e}")
    }
    print(env.get("TOKEN") ?? "sem token")
}
```

Ele também não troca variável que já existe.

## Argumentos

Com `jabu run soma.jabu 1 2 3`, o `env.args()` é `["1", "2", "3"]`:

```jabu
import jabu/env

fn main() {
    let numeros = env.args()
    if numeros.length == 0 {
        print("use assim: jabu run soma.jabu 1 2 3")
        return
    }
    var total = 0
    for texto in numeros {
        total = total + (texto.to_int() catch 0)
    }
    print(total)
}
```

Funciona do mesmo jeito com o executável do `jabu build`: `./build/soma 1 2 3`.
