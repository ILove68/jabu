# Colocando no ar

Seu programa em Jabu vira um executável. Pra colocar na internet você precisa de um lugar que compile e rode ele. O jeito mais simples é com um `Dockerfile`, que funciona na Discloud e em qualquer hospedagem com Docker.

## O Dockerfile

Coloca esse arquivo do lado do seu `main.jabu`:

```
FROM debian:bookworm-slim AS build
ARG JABU_VERSION=1.0.0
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
