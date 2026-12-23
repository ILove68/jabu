<!-- description: jabu/tests: testar seu código em Jabu, com o que passou, o que falhou e o placar final, sem instalar nada. -->
# jabu/tests: testar seu código

```
import jabu/tests
```

Você declara os casos, e o `jabu/tests` executa cada um e mostra o que passou, o que falhou e o placar final.

```jabu
import jabu/tests

fn main() {
    tests.test([
        tests.Test {
            description: "soma",
            handler: fn(): bool { return 1 + 1 == 2 },
        },
        tests.Test {
            description: "texto",
            handler: fn(): bool { return "jup".length == 3 },
        },
        tests.Test {
            description: "falha de propósito",
            handler: fn(): bool { return 1 + 1 == 3 },
        },
    ])
}
```

```
  ✓ soma
  ✓ texto
  ✗ falha de propósito

  2 passed, 1 failed
```

## Como funciona

- Cada caso é um `tests.Test`, com `description` (o nome que aparece no relatório) e `handler` (a função que roda o teste).
- O `handler` devolve `true` se passou e `false` se falhou. Quem sabe o valor certo é você, na condição escrita dentro dele.
- Os casos rodam na ordem da lista, e um que falha não impede os próximos.
- Um teste que demora 100 ms ou mais mostra o tempo do lado.
- No terminal a saída é colorida. Num arquivo ou num pipe, sai só o texto.

## Rodando com `jabu test`

O `jabu test` acha todos os arquivos `.test.jabu` do projeto, compila, roda e soma os resultados:

```sh
jabu test                  # a pasta atual e as de dentro dela
jabu test testes           # só uma pasta
jabu test testes/api.test.jabu  # só um arquivo
```

```
testes/api.test.jabu
  ✓ responde 200
  ✗ recusa sem token

testes/texto.test.jabu
  ✓ maiúsculas

Failed:
  ✗ testes/api.test.jabu: recusa sem token

Files  1 passed, 1 failed
Tests  2 passed, 1 failed
Time   74 ms
```

- Um arquivo de teste termina em `.test.jabu`, como `soma.test.jabu`, em qualquer pasta, e tem um `fn main()`. Pra rodar um arquivo com outro nome, passe o caminho dele.
- Ficam de fora `jabu_modules`, `node_modules`, `build`, pastas que começam com ponto e links.
- Se um arquivo não compila, ou o programa quebra no meio, ele conta como falha e os outros rodam do mesmo jeito.
- O comando termina com código 0 só quando tudo passou, e com 1 quando algo falhou, então serve pra CI. Já o `jabu run` de um arquivo de teste termina com 0 mesmo com falhas.
- Os programas rodam na pasta em que você chamou o `jabu test`.

Se o `jabu.json` tem um script chamado `test`, o `jabu test` roda esse script. Dentro dele, `jabu test` é o comando, então dá pra fixar a pasta:

```json
"scripts": { "test": "jabu test testes" }
```

## Tudo do jabu/tests

| | O que faz |
|---|---|
| `tests.Test { description, handler }` | um caso de teste |
| `tests.test(casos)` | roda a lista de casos e mostra o resultado |
