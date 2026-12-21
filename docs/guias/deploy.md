# Publicando na Discloud e no Docker

A pasta `Jabu - Discloud/api` já vem pronta com tudo isto.

## Docker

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
COPY --from=build /app/build/main /app/api
WORKDIR /app
ENV PORT=8080
EXPOSE 8080
CMD ["/app/api"]
```

```
docker build -t minha-api .
docker run --rm -p 8080:8080 minha-api
```

A imagem final só tem o programa compilado, sem compilador e sem a Jabu.

## Discloud

A Discloud roda Python e Node, não Docker. O truque é um `start.py` pequeno que baixa a Jabu,
compila e troca o processo pelo seu programa. Ele está em `Jabu - Discloud/api/start.py`.

`discloud.config`:

```
NAME=Jabu API
TYPE=site
ID=meu-subdominio
MAIN=start.py
RAM=512
APT=go-build, tools
VERSION=latest
```

- `APT=go-build` instala o gcc, que a Jabu usa para compilar.
- `APT=tools` instala o curl, que o `http.fetch` usa.
- Sites usam a porta 8080, que é o padrão quando `PORT` não existe.
- Para um bot sem site, use `TYPE=bot` e tire o `ID`.

Mande a pasta num `.zip` (sem `build`, `data` e `.jabu`) pelo painel ou com `discloud up`.

## Outros lugares

Qualquer serviço que rode Docker (Railway, Fly.io, Render, uma VPS) funciona com o Dockerfile acima.
Numa VPS Linux, dá até para pular o Docker: `jabu build main.jabu` e rodar `build/main`.
