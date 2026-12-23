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
- O que está dentro de `<script>` e `<style>` é copiado sem mexer. A exceção é o [`<script server>`](#javascript-reativo).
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

## CSS e imagens

Coloque os arquivos numa pasta `public/`, ao lado de onde o programa roda, e adicione a rota `web.public()`. O arquivo `public/estilo.css` fica em `/estilo.css`:

```jabu
import jabu/http
import jabu/web

fn inicio(req: http.Request): http.Response {
    return <html>
        <head><web.Css href="/estilo.css" /></head>
        <body>
            <web.Img src="/logo.png" alt="Logo do site" />
            <web.Img src="/fotos/praia.jpg" alt="Praia" class="foto" width={400} lazy />
        </body>
    </html>
}

fn main() {
    http.serve(8080, [http.get("/", inicio), web.public()]) catch e {
        print(e)
    }
}
```

- **Mudou o arquivo, o navegador pega o novo.** O endereço sai com a versão dele, como `/estilo.css?v=81723`. Pra JavaScript e outros arquivos, use `web.asset`: `<script src={web.asset("/app.js")}></script>`.
- **A página não pula quando a imagem chega.** O `web.Img` lê a largura e a altura de PNG, JPG, GIF e WebP. Com `width`, a altura acompanha a proporção. Se o seu CSS limita a largura, use `img { max-width: 100%; height: auto; }`.
- O `alt` é obrigatório: é o texto pra quem não vê a imagem. Se ela é só decoração, use `alt=""`.
- `lazy` só baixa a imagem quando ela está perto de aparecer na tela.
- Se o arquivo não existe, a Jabu avisa no terminal.
- Endereços de outros sites (`https://...`) também funcionam, sem versão nem tamanho.

Pra pouco CSS, uma tag `<style>` na página resolve, e um estilo solto aceita valor: `style="color: {cor}"`. As tags normais `<img>` e `<link>` continuam valendo.

## JavaScript reativo

Coloque um `<script server>` como a primeira coisa dentro de um elemento. Esse JavaScript roda **no servidor**, recebe valores da Jabu e devolve um objeto: o estado. A página já sai com os valores prontos, e no navegador ela se atualiza sozinha quando o estado muda.

```jabu
import jabu/http
import jabu/web

struct Item {
    nome: str
    preco: int
}

// Roda no navegador, e enxerga o estado pelo nome
js fn total() {
    return itens.reduce((soma, item) => soma + item.preco, 0)
}

js fn tirar(i) {
    itens.splice(i, 1)
}

fn Carrinho(itens: [Item]) {
    return <section>
        <script server itens={itens} limite={50}>
            const ordenados = itens.sort((a, b) => a.preco - b.preco)
            return { itens: ordenados, limite, nome: "" }
        </script>

        <input :model="nome" placeholder="Seu nome">
        <p :if="nome">Oi, {js: nome}!</p>
        <ul>
            <li :for="item, i in itens">
                {js: item.nome} <button @click="tirar(i)">Tirar</button>
            </li>
        </ul>
        <strong :class="{caro: total() > limite}">Total: {js: total()}</strong>
    </section>
}

fn inicio(req: http.Request): http.Response {
    let itens = [Item { nome: "Café", preco: 20 }, Item { nome: "Pão", preco: 5 }]
    return <html><body><Carrinho itens={itens} /></body></html>
}

fn main() {
    http.serve(8080, [http.get("/", inicio)]) catch e {
        print(e)
    }
}
```

| | O que faz |
|---|---|
| `<script server nome={valor}>` | roda no servidor. Os atributos viram variáveis do JavaScript: textos, números, bools, listas, mapas e structs |
| `js fn nome(a) { ... }` | uma função em JavaScript, que roda no navegador. Vale pra todo o arquivo e pode usar `await` |
| `{js: conta}` | mostra um valor, sempre escapado |
| `@click="..."` | roda quando o evento acontece. Também `@submit.prevent`, `@keydown.enter` e `.stop`; o evento está em `$event` |
| `:model="nome"` | liga um campo do formulário a um valor do estado, nos dois sentidos |
| `:if="..."` | o elemento só existe quando é verdade |
| `:for="item, i in itens"` | repete o elemento. Com `:if` junto, escolhe os itens |
| `:class="{ativo: n > 1}"`, `:disabled="..."` | qualquer atributo, calculado |

- **O que o script devolve vai pro navegador, e todo mundo pode ler.** Senhas e tokens podem entrar no script, mas não podem estar no `return`.
- `{valor}` é Jabu, feito uma vez no servidor. `{js: valor}` muda com o estado.
- As `js fn` usadas em `{js: ...}` também rodam no servidor, pra página já sair pronta. O que só existe no navegador (`window`, `fetch`) fica nas que são chamadas por `@click` e outros eventos.
- `:` e `@` só funcionam dentro do elemento que tem o `<script server>`. Cada um tem o próprio estado.
- O script do servidor não tem `await`, rede nem arquivos: busque os dados na Jabu e passe como atributo. Ele pode usar até 2 segundos e 64 MB.
- Um erro no script aparece no terminal com o arquivo e a linha, e só aquele pedaço da página some.
- Um `int` maior que 9007199254740991, como um id do Discord, chega como texto, porque o JavaScript perderia os últimos dígitos.
- O navegador usa `new Function`: um cabeçalho `Content-Security-Policy` precisa permitir `'unsafe-eval'`.

O motor é o [QuickJS](https://github.com/quickjs-ng/quickjs), que já vem na Jabu. Na primeira vez ele é compilado, o que demora alguns segundos, e fica guardado em `~/.jabu/cache`. Só os programas com `<script server>` levam ele junto.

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
| `web.public()` | a rota dos arquivos da pasta `public/` |
| `<web.Css href="..." />` | a tag de um arquivo CSS |
| `<web.Img src="..." alt="..." />` | uma imagem; `class`, `width` e `lazy` são opcionais |
| `web.asset(endereco)` | o endereço de um arquivo de `public/` com a versão dele |
| `web.page(status, html)` | resposta com esse status |
| `web.form(req)` | os campos de um formulário `POST`, como mapa |
| `web.cookie(req, nome)` | o valor de um cookie, ou `none` |
| `web.with_cookie(res, nome, valor)` | a resposta com um cookie (um por resposta) |

Inspirado no [JabuX](https://github.com/0xviny/jabux).
