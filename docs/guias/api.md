# Criando uma API

Uma API de notas: criar, listar, ver e apagar, salvando num arquivo. O código completo está em
`Jabu - Discloud/api/main.jabu`. Aqui vai a ideia, em partes.

## 1. As rotas

```
fn main() {
    let porta = (env.get("PORT") ?? "8080").to_int() catch 8080
    fs.make_folder("data") catch e {
        print("as notas não serão salvas: {e}")
    }

    let rotas = [
        http.get("/notes", listar),
        http.post("/notes", criar),
        http.get("/notes/:id", ver),
        http.delete("/notes/:id", apagar),
    ]
    http.serve(porta, rotas) catch e {
        print(e)
    }
}
```

A porta vem do ambiente porque é assim que a Discloud, o Docker e quase todo serviço de hospedagem funcionam.

## 2. Guardando os dados

Tudo vai num JSON: `{"next": 3, "notes": {"1": {...}, "2": {...}}}`.

```
fn carregar(): json.Value {
    var vazio = json.object()
    vazio = json.set(vazio, "next", json.num(1))
    vazio = json.set(vazio, "notes", json.object())
    let texto = fs.read("data/notes.json") catch e {
        return vazio
    }
    let dados = json.parse(texto) catch e {
        return vazio
    }
    return dados
}

fn salvar(dados: json.Value): ! str {
    fs.write("data/notes.json", json.encode(dados))?
}
```

Repare no `?` em `salvar`: se o `fs.write` falhar, o erro sobe para quem chamou, que decide o que responder.

## 3. Criando uma nota

```
fn criar(req: http.Request): http.Response {
    let entrada = json.parse(req.body) catch e {
        return erro(400, "o corpo não é JSON: {e}")
    }
    let texto = json.text(entrada, "text") ?? ""
    if texto.trim() == "" {
        return erro(400, "mande \{\"text\": \"...\"\}")
    }

    var dados = carregar()
    let id = json.int(dados, "next") ?? 1
    var nota = json.object()
    nota = json.set(nota, "id", json.num(id))
    nota = json.set(nota, "text", json.str(texto.trim()))

    let notas = json.get(dados, "notes") ?? json.object()
    dados = json.set(dados, "notes", json.set(notas, "{id}", nota))
    dados = json.set(dados, "next", json.num(id + 1))
    salvar(dados) catch e {
        return erro(500, "não consegui salvar: {e}")
    }
    return http.json(201, json.encode(nota))
}
```

Cada coisa que pode dar errado (JSON inválido, campo faltando, disco cheio) tem a sua resposta.
O compilador não deixa você esquecer nenhuma.

## 4. Testando

```
jabu run main.jabu
curl -X POST -d '{"text": "comprar jabuticaba"}' localhost:8080/notes
curl localhost:8080/notes
curl -X DELETE localhost:8080/notes/1
```

## Próximos passos

- Exigir um token: compare `req.headers.get("authorization")` com `env.get("API_TOKEN")`.
- Liberar para sites no navegador: envolva as respostas com `http.cors(...)`.
- Publicar: veja [Publicando na Discloud e no Docker](deploy.md).
