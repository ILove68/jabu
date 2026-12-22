# Colocando no ar

Seu programa em Jabu vira um executável. Pra colocar na internet você precisa de um lugar que compile e rode ele. O jeito mais simples é com um `Dockerfile`, que funciona na Discloud e em qualquer hospedagem com Docker.

## Com a imagem pronta da Jabu

Toda versão da Jabu tem uma imagem Docker pronta, em `ghcr.io/jabulang/jabu`, pra computadores normais e pra ARM. Ela já vem com a Jabu, o compilador de C e o que a biblioteca padrão precisa (pra `https` e `wss://`). Quando ela liga:

1. instala os pacotes do `jabu.json`, se tiver algum;
2. roda o projeto: o `"main"` do `jabu.json`, ou o `main.jabu`.

O `Dockerfile` do seu projeto fica com duas linhas:

```
FROM ghcr.io/jabulang/jabu:latest
COPY . /app
```

Pra rodar outro arquivo em vez do `main` do `jabu.json`, use a variável `MAIN` (`MAIN=bot/main.jabu`) ou coloque no fim do Dockerfile: `CMD ["bot/main.jabu"]`.

Testando sem nem criar o Dockerfile:

```
docker run --rm -p 8080:8080 -v "$PWD":/app ghcr.io/jabulang/jabu
```

Lá dentro o `JABU_ENV` já é `production`, então o `.env.production` vale (veja [jabu/env](../std/env.md)). E quando a hospedagem manda parar, o programa recebe o aviso e fecha na hora.

## Um Dockerfile menor

A imagem pronta é a mais fácil, mas carrega o compilador de C junto. Se você quer a menor imagem possível, compila numa etapa e leva só o executável pra outra. Coloca esse arquivo do lado do seu `main.jabu`:

```
FROM debian:bookworm-slim AS build
ARG JABU_VERSION=1.7.0
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev curl ca-certificates
RUN curl -fsSL "https://github.com/jabulang/jabu/releases/download/v${JABU_VERSION}/jabu-${JABU_VERSION}-linux-x86_64.tar.gz" \
    | tar -xz -C /opt && ln -s "/opt/jabu-${JABU_VERSION}-linux-x86_64/jabu" /usr/local/bin/jabu
WORKDIR /app
COPY main.jabu .
RUN jabu build main.jabu

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends curl ca-certificates
WORKDIR /app
COPY --from=build /app/build/main /app/api
ENV PORT=8080
EXPOSE 8080
CMD ["/app/api"]
```

A primeira parte baixa a Jabu e compila. A segunda pega só o executável pronto, então a imagem final fica pequena.

Se o seu projeto tiver mais arquivos `.jabu`, troca o `COPY main.jabu .` por `COPY . .`.

Testando no seu PC:

```
docker build -t minha-api .
docker run --rm -p 8080:8080 minha-api
```

## Na Discloud

Do lado do Dockerfile, cria o `discloud.config`:

```
NAME=Minha API
TYPE=site
ID=minha-api
MAIN=Dockerfile
RAM=512
```

O `ID` vira o endereço: `minha-api.discloud.app`. Depois é só compactar a pasta num `.zip` e mandar pelo painel, ou rodar `discloud up`.

Pra um bot, que não precisa de endereço, use `TYPE=bot` e apague a linha do `ID`.

## Lembretes

- Seu programa precisa usar a porta da variável `PORT`. Os exemplos fazem isso com `env.get("PORT") ?? "8080"`.
- Token e senha vão em variável de ambiente, nunca no código.
- Arquivos que o programa cria dentro do container somem quando você sobe uma versão nova.
