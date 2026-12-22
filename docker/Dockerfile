# The Jabu image: the compiler, a C compiler for it to use, and what the standard library needs.
#
#   docker run --rm -v "$PWD":/app ghcr.io/jabulang/jabu              # runs the project in the folder
#   docker run --rm -v "$PWD":/app ghcr.io/jabulang/jabu bot.jabu     # or one file
#   docker run --rm -v "$PWD":/app -e MAIN=bot/main.jabu ghcr.io/jabulang/jabu
#
# It is built by .github/workflows/docker.yml for every release, for amd64 and arm64, from the
# release's own files: put jabu-linux-x86_64.tar.gz and jabu-linux-arm64.tar.gz next to this file.
FROM ubuntu:24.04

# gcc and libc6-dev: Jabu turns the program into C and compiles it with them.
# libssl3: wss:// in jabu/ws. curl and ca-certificates: jabu install and jabu/http's https.
RUN apt-get update \
 && apt-get install -y --no-install-recommends gcc libc6-dev libssl3 curl ca-certificates tar \
 && rm -rf /var/lib/apt/lists/*

ARG TARGETARCH
COPY jabu-linux-*.tar.gz /tmp/
RUN set -e; \
    case "${TARGETARCH:-amd64}" in \
      amd64) arch=x86_64 ;; \
      arm64) arch=arm64 ;; \
      *) echo "Jabu has no build for $TARGETARCH" >&2; exit 1 ;; \
    esac; \
    mkdir -p /opt/jabu; \
    tar -xzf "/tmp/jabu-linux-$arch.tar.gz" -C /opt/jabu --strip-components=1; \
    ln -s /opt/jabu/jabu /usr/local/bin/jabu; \
    rm /tmp/jabu-linux-*.tar.gz

COPY jabu-start /usr/local/bin/jabu-start
RUN chmod +x /usr/local/bin/jabu-start

# The program reads its .env with this mode (see jabu/env), and prints its logs right away.
ENV JABU_ENV=production
WORKDIR /app
ENTRYPOINT ["jabu-start"]
