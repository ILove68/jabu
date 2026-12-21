# std/http: servidores web e requisições

```
import "std/http"
```

## Um servidor em 10 linhas

```jabu
import "std/http"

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

Rode e abra http://localhost:8080/?nome=Ana. Cada requisição aparece no terminal: `GET / 200`.

## Rotas

Cada rota liga um método e um caminho a uma função `fn(http.Request): http.Response`.

```
http.get("/usuarios", listar)
http.post("/usuarios", criar)
http.put("/usuarios/:id", trocar)
http.patch("/usuarios/:id", editar)
http.delete("/usuarios/:id", apagar)
http.route("HEAD", "/x", funcao)     // qualquer método
```

Uma parte que começa com `:` é um parâmetro: em `/usuarios/:id`, o pedido `/usuarios/7` dá `req.params["id"] == "7"`.
A barra no fim não importa (`/usuarios/` é igual a `/usuarios`).

Sem rota para o caminho, a resposta é **404**. Com o caminho certo e o método errado, é **405**.
Um `OPTIONS` (o que o navegador pergunta antes de chamar uma API de outro site) recebe 204 com CORS.

## A requisição: `http.Request`

| Campo | Tipo | Exemplo |
|---|---|---|
| `method` | `str` | `"POST"` |
| `path` | `str` | `"/usuarios/7"` |
| `query` | `{str: str}` | `?pagina=2` → `{"pagina": "2"}` |
| `params` | `{str: str}` | `/usuarios/:id` → `{"id": "7"}` |
| `headers` | `{str: str}` | nomes em minúsculas: `req.headers.get("authorization")` |
| `body` | `str` | o corpo, por exemplo um JSON |

## A resposta: `http.Response`

| Função | Cria |
|---|---|
| `http.text(status, texto)` | texto puro |
| `http.html(status, html)` | uma página |
| `http.json(status, json_texto)` | JSON. Use com `json.encode(...)` |
| `http.redirect(url)` | 302 para outro endereço |
| `http.with_header(resp, nome, valor)` | a mesma resposta com mais um cabeçalho |
| `http.cors(resp)` | a resposta liberada para sites no navegador |

Ou monte na mão: `http.Response { status: 418, headers: {}, body: "sou um bule" }`.

## Uma API JSON completa

```jabu
import "std/http"
import "std/json"
import "std/env"

fn erro(status: int, mensagem: str): http.Response {
    var corpo = json.object()
    corpo = json.set(corpo, "erro", json.str(mensagem))
    return http.json(status, json.encode(corpo))
}

fn somar(req: http.Request): http.Response {
    let dados = json.parse(req.body) catch e {
        return erro(400, "JSON inválido: {e}")
    }
    let a = json.int(dados, "a") ?? 0
    let b = json.int(dados, "b") ?? 0
    var corpo = json.object()
    corpo = json.set(corpo, "resultado", json.num(a + b))
    return http.json(200, json.encode(corpo))
}

fn usuario(req: http.Request): http.Response {
    let id = req.params["id"]
    if id == "0" {
        return erro(404, "usuário {id} não existe")
    }
    var corpo = json.object()
    corpo = json.set(corpo, "id", json.str(id))
    return http.json(200, json.encode(corpo))
}

fn main() {
    let porta = (env.get("PORT") ?? "8080").to_int() catch 8080
    let rotas = [
        http.post("/somar", somar),
        http.get("/usuarios/:id", usuario),
    ]
    http.serve(porta, rotas) catch e {
        print("o servidor parou: {e}")
    }
}
```

```
curl -X POST -d '{"a": 2, "b": 3}' localhost:8080/somar     # {"resultado":5}
curl localhost:8080/usuarios/0                              # {"erro":"usuário 0 não existe"}
```

## Chamando outros servidores

| Função | Devolve |
|---|---|
| `http.fetch(metodo, url, cabecalhos, corpo)` | `http.Response ! str` |
| `http.get_text(url)` | `str ! str`: o corpo, ou erro se o status for 400 ou mais |
| `http.url_encode(t)` / `http.url_decode(t)` | texto seguro para URL e de volta |

HTTPS funciona. Por baixo, o `fetch` usa o `curl`, que já vem no Windows 10+ e na maioria dos Linux.

```jabu
import "std/http"
import "std/json"

fn main() {
    let resposta = http.fetch("GET", "https://api.github.com/repos/jabulang/jabu", {"User-Agent": "jabu"}, "") catch e {
        print("sem internet? {e}")
        return
    }
    print(resposta.status)
    let repo = json.parse(resposta.body) catch json.null()
    print(json.int(repo, "stargazers_count") ?? 0)
}
```

Mandando JSON:

```
let corpo = "\{\"content\": \"oi do Jabu\"\}"
let r = http.fetch("POST", url, {"Content-Type": "application/json"}, corpo)?
```

## Limites desta versão

- O servidor atende **uma requisição por vez**. Para APIs pequenas e médias isso basta (cada resposta
  leva microssegundos), mas uma rota lenta segura as outras.
- Corpo até 10 MB e cabeçalhos até 64 KB por requisição. Uma conexão parada por 15 s é fechada.
- O `fetch` não devolve os cabeçalhos da resposta, só o status e o corpo.
- Ainda não há WebSocket.
