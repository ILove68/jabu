# jabu/http: criando uma API

```
import jabu/http
```

## Uma API em 10 linhas

```jabu
import jabu/http

fn ola(req: http.Request): http.Response {
    let nome = req.query.get("nome") ?? "mundo"
    return http.text(200, "Olá, {nome}!")
}

fn main() {
    let rotas = [http.get("/", ola)]
    http.serve(8080, rotas) catch e {
        print(e)
    }
}
```

Roda e abre http://localhost:8080/?nome=Ana no navegador. Cada requisição aparece no terminal, tipo `GET / 200`.

## Rotas

Uma rota liga um caminho a uma função. A função recebe a requisição e devolve a resposta.

```
http.get("/usuarios", listar)
http.post("/usuarios", criar)
http.put("/usuarios/:id", trocar)
http.patch("/usuarios/:id", editar)
http.delete("/usuarios/:id", apagar)
```

Uma parte com `:` no começo é um parâmetro. Com a rota `/usuarios/:id`, quem acessa `/usuarios/7` chega na função com `req.params["id"]` valendo `"7"`.

Você não precisa tratar caminho que não existe: a Jabu responde 404 sozinha. Se o caminho existe mas com outro método (um `POST` numa rota só de `GET`), ela responde 405.

## O que chega: `http.Request`

| Campo | O que tem |
|---|---|
| `req.method` | `"GET"`, `"POST"`... |
| `req.path` | o caminho, tipo `"/usuarios/7"` |
| `req.params` | os `:parametros` da rota |
| `req.query` | o que vem depois do `?` na URL |
| `req.headers` | os cabeçalhos, com o nome em minúsculas |
| `req.body` | o corpo, normalmente um JSON |

## O que volta: `http.Response`

| Função | Devolve |
|---|---|
| `http.text(status, texto)` | texto |
| `http.html(status, html)` | uma página |
| `http.json(status, texto)` | JSON (use com `json.encode`) |
| `http.redirect(url)` | manda o navegador pra outro endereço |
| `http.with_header(resp, nome, valor)` | a mesma resposta com mais um cabeçalho |
| `http.cors(resp)` | libera a resposta pra sites em outro domínio |

## Uma API com JSON

```jabu
import jabu/http
import jabu/json
import jabu/env

fn erro(status: int, mensagem: str): http.Response {
    var corpo = json.object()
    corpo = json.set(corpo, "erro", json.str(mensagem))
    return http.json(status, json.encode(corpo))
}

fn somar(req: http.Request): http.Response {
    let dados = json.parse(req.body) catch e {
        return erro(400, "mande um JSON: {e}")
    }
    let a = json.int(dados, "a") ?? 0
    let b = json.int(dados, "b") ?? 0

    var corpo = json.object()
    corpo = json.set(corpo, "resultado", json.num(a + b))
    return http.json(200, json.encode(corpo))
}

fn main() {
    let porta = (env.get("PORT") ?? "8080").to_int() catch 8080
    let rotas = [http.post("/somar", somar)]
    http.serve(porta, rotas) catch e {
        print(e)
    }
}
```

Testando no terminal:

```
curl -X POST -d '{"a": 2, "b": 3}' localhost:8080/somar
```

A porta vem da variável `PORT`, porque é assim que a maioria das hospedagens passa a porta pro seu programa.

## Chamando outra API

```jabu
import jabu/http
import jabu/json

fn main() {
    let resposta = http.fetch("GET", "https://api.github.com/repos/jabulang/jabu", {"User-Agent": "jabu"}, "") catch e {
        print("não consegui: {e}")
        return
    }
    let repo = json.parse(resposta.body) catch json.null()
    print("estrelas: {json.int(repo, "stargazers_count") ?? 0}")
}
```

`http.fetch(método, url, cabeçalhos, corpo)` devolve uma `http.Response` com `status` e `body`. Pra um GET simples, `http.get_text(url)` já devolve o corpo direto.

O `fetch` usa o `curl` do sistema, que já vem no Windows 10 e 11 e na maioria dos Linux.

## O que ainda não dá

- O servidor atende uma requisição de cada vez. Pra maioria das APIs não faz diferença, mas uma rota que demora segura as outras.
- Pra WebSocket, use o [jabu/ws](ws.md).
- Ainda não dá pra servir arquivo binário, como imagem.
