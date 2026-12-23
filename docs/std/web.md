<!-- description: jabu/web: HTML dentro do código em Jabu, com componentes, escape automático e HTMX, sem instalar nada. -->
# jabu/web: HTML dentro do código

```
import jabu/web
```

Num arquivo que importa o `jabu/web`, você escreve HTML direto no código. A página sai pronta do servidor, sem Node e sem framework no navegador.

```jabu
import jabu/http
import jabu/web

fn inicio(req: http.Request): http.Response {
    let nome = req.query.get("nome") ?? "mundo"
    return <html>
        <body><h1>Olá, {nome}!</h1></body>
    </html>
}

fn main() {
    http.serve(8080, [http.get("/", inicio)]) catch e {
        print(e)
    }
}
```

É um arquivo `.jabu` normal: `jabu run`, `jabu check`, `jabu build` e os erros no editor funcionam igual. Um site completo está em [examples/site.jabu](../../examples/site.jabu).

## Valores

Entre `{}` vai qualquer código da Jabu:

```jabu
import jabu/web

fn main() {
    let nome = "<b>Ana</b>"
    let link = "/perfil"
    let aberto = true
    let html = <a href={link} class="botao {nome.lower()}" hidden={!aberto}>Oi, {nome}</a>
    print(html.code)
}
```

- Todo valor é escapado: o `<b>` ali em cima aparece como texto e não vira HTML.
- Um pedaço de HTML tem o tipo `web.Html`. Quando o valor é `web.Html`, ou uma lista deles, ele entra como está. O compilador sabe a diferença.
- Em `href`, `src`, `action`, `hx-get` e parecidos, um endereço perigoso como `javascript:` vira `#`.
- Um atributo com `bool` aparece ou some: `disabled={false}` não escreve nada. Os `aria-` e `data-` escrevem `true` ou `false`.
- Aspas duplas aceitam `{valor}` no meio. Aspas simples são texto puro, boas pra JSON: `hx-vals='{"a": 1}'`.
- Em `onclick` e outros `on...` não entra valor, porque ali é JavaScript. Coloque num `data-` e leia com `this.dataset`.
- O que está dentro de `<script>` e `<style>` é copiado sem mexer.
- Pra escrever uma chave no texto, use `&#123;` e `&#125;`.

Um valor que pode ser `none` ou dar erro precisa ser tratado antes, como no resto da Jabu.

## Condições e repetições

```jabu
import jabu/web

fn Lista(itens: [str], dono: str?) {
    return <section>
        {if let nome = dono}
            <h2>Lista de {nome}</h2>
        {/if}
        {if itens.length == 0}
            <p>Nada aqui.</p>
        {else if itens.length > 100}
            <p>É muita coisa.</p>
        {else}
            <ul>
                {for i, item in itens}
                    <li>{i + 1}. {item}</li>
                {/for}
            </ul>
        {/if}
    </section>
}

fn main() {
    print(Lista(["pão", "café"], "Ana").code)
}
```

Também vale `{for n in 1 to 10}`. HTML com `{if}` ou `{for}` não pode ficar na condição de um `while`, num `else if` nem do lado direito de `and`, `or`, `??` e `catch`: guarde numa variável antes.

## Componentes

Um componente é uma função com nome em maiúscula que devolve HTML. Os parâmetros são os atributos, em qualquer ordem:

```jabu
import jabu/web

fn Cartao(titulo: str, children: web.Html, nota: str?, destaque: bool) {
    return <section class={web.classes({"cartao": true, "destaque": destaque})}>
        <h2>{titulo}</h2>
        {children}
        {if let texto = nota}<small>{texto}</small>{/if}
    </section>
}

fn main() {
    let pagina = <Cartao titulo="Oi" destaque>
        <p>O que está dentro chega em children.</p>
    </Cartao>
    print(pagina.code)
}
```

- `children: web.Html` recebe o que está entre as tags. Sem ele, o componente não aceita nada dentro.
- Um parâmetro opcional (`str?`) pode ficar de fora.
- `destaque` sozinho é o mesmo que `destaque={true}`.
- Se faltar ou sobrar um atributo, ou o tipo estiver errado, a Jabu avisa quando compila.

Componentes de outros arquivos são importados como qualquer função:

```
import "componentes/cartao": Cartao    // <Cartao ...>
import "componentes/cartao"            // <cartao.Cartao ...>
import "./componentes/"                // <componentes.Cartao ...>, de qualquer arquivo da pasta
```

## Respostas e rotas

Numa função que devolve `http.Response`, dá pra devolver o HTML direto: vira uma resposta 200. Pra outro status, use `web.page`. Se a página começa com `<html>`, o `<!doctype html>` entra sozinho.

As rotas são as do [jabu/http](http.md), inclusive `http.static` pra imagens e CSS:

```jabu
import jabu/http
import jabu/web

fn main() {
    http.serve(8080, [
        http.get("/", fn(req) { return <h1>Início</h1> }),
        http.static("/", "public"),
        http.fallback(fn(req) { return web.page(404, <h1>Não achei</h1>) }),
    ]) catch e {
        print(e)
    }
}
```

## Formulários e cookies

```jabu
import jabu/http
import jabu/web

fn entrar(req: http.Request): http.Response {
    let nome = web.form(req).get("nome") ?? ""
    return web.with_cookie(web.page(200, <p>Oi, {nome}!</p>), "nome", nome)
}

fn main() {
    http.serve(8080, [http.post("/entrar", entrar)]) catch e {
        print(e)
    }
}
```

O `jabu/web` não tem proteção contra CSRF. O cookie sai com `HttpOnly` e `SameSite=Lax`, mas sem `Secure`.

## Tudo do jabu/web

| | O que faz |
|---|---|
| `web.Html` | o tipo de um pedaço de HTML; o texto está em `.code` |
| `web.raw(texto)` | texto que já é HTML. Nunca use com o que o usuário escreveu |
| `web.join(lista)` | junta vários `web.Html` |
| `web.escape(texto)` | escapa um texto na mão |
| `web.url(endereco)` | o endereço, ou `#` se for perigoso |
| `web.classes({"a": true})` | os nomes que são `true`, separados por espaço |
| `web.htmx()` | a tag do script do [HTMX](https://htmx.org), pro `<head>` (baixado do unpkg.com) |
| `web.page(status, html)` | resposta com esse status |
| `web.form(req)` | os campos de um formulário `POST`, como mapa |
| `web.cookie(req, nome)` | o valor de um cookie, ou `none` |
| `web.with_cookie(res, nome, valor)` | a resposta com um cookie (um por resposta) |

Inspirado no [JabuX](https://github.com/0xviny/jabux).
