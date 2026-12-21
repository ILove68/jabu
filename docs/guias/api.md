# Criando uma API

Vamos fazer uma API de notas: dá pra criar, listar, ver e apagar, e tudo fica salvo num arquivo. O código completo está em [examples/notas.jabu](https://github.com/jabulang/jabu/blob/main/examples/notas.jabu). Aqui vai passo a passo.

## 1. Um servidor que responde

```jabu
import jabu/http

fn inicio(req: http.Request): http.Response {
    return http.text(200, "a API está viva")
}

fn main() {
    http.serve(8080, [http.get("/", inicio)]) catch e {
        print(e)
    }
}
```

Roda com `jabu run main.jabu` e abre http://localhost:8080. Se aparecer o texto, deu certo.

## 2. Respondendo JSON

APIs normalmente falam JSON. Vamos fazer uma função que monta a resposta, pra não repetir em todo lugar:

```
fn responder(status: int, valor: json.Value): http.Response {
    return http.json(status, json.encode(valor))
}

fn erro(status: int, mensagem: str): http.Response {
    var corpo = json.object()
    corpo = json.set(corpo, "erro", json.str(mensagem))
    return responder(status, corpo)
}
```

## 3. Guardando as notas

As notas ficam num arquivo `data/notes.json`. Uma função lê, outra salva:

```
fn carregar(): json.Value {
    let texto = fs.read("data/notes.json") catch e {
        return json.object()
    }
    let dados = json.parse(texto) catch e {
        return json.object()
    }
    return dados
}

fn salvar(dados: json.Value): ! str {
    fs.write("data/notes.json", json.encode(dados))?
}
```

Se o arquivo ainda não existir (na primeira vez), o `catch` devolve um objeto vazio e a API segue normal. O `?` no `salvar` passa o erro pra quem chamou decidir o que responder.

## 4. Criando uma nota

```
fn criar(req: http.Request): http.Response {
    let entrada = json.parse(req.body) catch e {
        return erro(400, "o corpo precisa ser um JSON")
    }
    let texto = json.text(entrada, "texto") ?? ""
    if texto == "" {
        return erro(400, "faltou o texto da nota")
    }

    var dados = carregar()
    let id = "{json.keys(dados).length + 1}"
    var nota = json.object()
    nota = json.set(nota, "texto", json.str(texto))
    dados = json.set(dados, id, nota)

    salvar(dados) catch e {
        return erro(500, "não consegui salvar")
    }
    return responder(201, nota)
}
```

Cada coisa que pode dar errado tem sua resposta: JSON inválido, texto faltando, disco cheio. E a Jabu não deixa você esquecer de nenhuma, porque o `parse` e o `salvar` podem falhar e precisam do `catch`.

## 5. As rotas

```
fn main() {
    fs.make_folder("data") catch e {
        print("não consegui criar a pasta data: {e}")
    }
    let rotas = [
        http.get("/notas", listar),
        http.post("/notas", criar),
        http.get("/notas/:id", ver),
        http.delete("/notas/:id", apagar),
    ]
    http.serve(8080, rotas) catch e {
        print(e)
    }
}
```

## 6. Testando

```
curl -X POST -d '{"texto": "comprar jabuticaba"}' localhost:8080/notas
curl localhost:8080/notas
curl -X DELETE localhost:8080/notas/1
```

## E agora?

- Pra exigir uma senha, compare `req.headers.get("authorization")` com uma variável de ambiente.
- Pra um site no navegador poder chamar sua API, passe as respostas por `http.cors(...)`.
- Pra colocar no ar, veja [Colocando no ar](deploy.md).
