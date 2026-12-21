# Documentação da Jabu

Tudo o que a Jabu 1.0 sabe fazer, com exemplos que você pode copiar e rodar.
Cada exemplo com `fn main()` é um programa completo: salve como `exemplo.jabu` e rode `jabu run exemplo.jabu`.

## A linguagem

1. [Começando](01-comecando.md): instalar, o primeiro programa e os comandos
2. [Valores e variáveis](02-valores.md): `let`, `var`, `int`, `bool`, `str` e operadores
3. [Texto](03-texto.md): interpolação, escapes e todos os métodos de texto
4. [Decisões e repetições](04-controle.md): `if`, `while`, `for`, `break` e `continue`
5. [Funções](05-funcoes.md): parâmetros, retorno e funções como valor
6. [Listas e mapas](06-colecoes.md): `[int]`, `{str: int}` e seus métodos
7. [Structs](07-structs.md): seus próprios tipos
8. [Opcionais e erros](08-opcionais-e-erros.md): `T?`, `none`, `??`, `T ! E`, `?` e `catch` (o try/catch da Jabu)
9. [Módulos e pacotes](09-modulos-e-pacotes.md): `import`, `pub`, `jabu install`
10. [Memória](10-memoria.md): como o coletor de lixo funciona

## Biblioteca padrão

- [std/fs](std/fs.md): arquivos e pastas
- [std/time](std/time.md): relógio e espera
- [std/env](std/env.md): variáveis de ambiente e argumentos
- [std/json](std/json.md): ler e escrever JSON
- [std/http](std/http.md): servidores web e requisições

## Guias

- [Criando uma API](guias/api.md): uma API de verdade, passo a passo
- [Publicando na Discloud e no Docker](guias/deploy.md)
- [Criando um pacote](guias/pacotes.md)
