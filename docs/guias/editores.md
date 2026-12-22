<!-- description: Como ver os erros e os tipos da Jabu no VS Code, Neovim, Helix, Zed, Sublime e outros editores, com o jabu lsp. -->
# Editores

A Jabu mostra os erros enquanto você digita, sublinhando a parte errada, e o tipo de cada nome quando você passa o mouse (ou aperta a tecla de hover do seu editor).

## VS Code

Instale a extensão **Jabu** no Marketplace do VS Code. Ela já traz as cores, os snippets, os erros e os tipos. Não precisa configurar nada.

## Outros editores: `jabu lsp`

Pros outros editores, a Jabu tem um servidor de linguagem (o LSP, um padrão que quase todo editor entende). Ele já vem com a Jabu: é o comando `jabu lsp`. Você só diz pro editor usar ele nos arquivos `.jabu`.

### Neovim

No `init.lua` (Neovim 0.11 ou mais novo):

```lua
vim.filetype.add({ extension = { jabu = "jabu" } })

vim.lsp.config("jabu", {
    cmd = { "jabu", "lsp" },
    filetypes = { "jabu" },
    root_markers = { "jabu.json", ".git" },
})
vim.lsp.enable("jabu")
```

O hover fica no `K`, e os erros aparecem do lado da linha.

### Helix

No `~/.config/helix/languages.toml`:

```toml
[language-server.jabu]
command = "jabu"
args = ["lsp"]

[[language]]
name = "jabu"
scope = "source.jabu"
file-types = ["jabu"]
roots = ["jabu.json"]
comment-token = "//"
indent = { tab-width = 4, unit = "    " }
language-servers = ["jabu"]
```

### Sublime Text

Instale o pacote **LSP** e, em *Preferences → Package Settings → LSP → Settings*:

```json
{
    "clients": {
        "jabu": {
            "enabled": true,
            "command": ["jabu", "lsp"],
            "selector": "source.jabu"
        }
    }
}
```

### Qualquer outro

Se o seu editor aceita um servidor de linguagem, o comando é `jabu lsp`, falando pela entrada e saída padrão (stdio). Por enquanto ele mostra os erros e os tipos no hover. Ir pra definição e completar nomes ainda não têm.
