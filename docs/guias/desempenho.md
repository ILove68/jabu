<!-- description: Quanto a Jabu gasta de tempo e memória, comparada com C, Go, Node, Bun e Python, nos mesmos programas. Dá pra rodar o teste na sua máquina. -->
# Desempenho

A Jabu vira C e é compilada com o gcc antes de rodar, então o que roda é um executável nativo, sem máquina virtual e sem JIT. Pra ver na prática quanto isso rende, a gente escreveu os mesmos programas em Jabu, C, Go, Node, Bun e Python e mediu.

Os resultados abaixo são de uma máquina Linux com Intel Xeon de 2,1 GHz e 2 núcleos. O tempo é a mediana de 10 voltas e a memória é o pico que o programa usou. Menos é melhor nos dois.

## fib(35): chamadas de função

Calcula Fibonacci do jeito recursivo, que faz uns 30 milhões de chamadas de função.

| Linguagem | Tempo | Memória |
|---|---:|---:|
| C (gcc -O2) | 28 ms | 1,6 MB |
| **Jabu** | **66 ms** | **1,7 MB** |
| Go | 66 ms | 1,8 MB |
| Bun | 109 ms | 19 MB |
| Node | 131 ms | 39 MB |
| Python | 1152 ms | 11 MB |

## Primos até 10 milhões: laços e lista

O crivo de Eratóstenes, com uma lista de 10 milhões de posições.

| Linguagem | Tempo | Memória |
|---|---:|---:|
| C (gcc -O2) | 54 ms | 11 MB |
| Go | 64 ms | 12 MB |
| **Jabu** | **91 ms** | **34 MB** |
| Bun | 209 ms | 105 MB |
| Node | 231 ms | 117 MB |
| Python | 2131 ms | 87 MB |

## 1 milhão de textos num mapa

Monta um texto novo em cada volta e soma num mapa com 5 mil chaves.

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Go | 87 ms | 6,9 MB |
| C (gcc -O2) | 101 ms | 2,1 MB |
| Node | 103 ms | 42 MB |
| **Jabu** | **119 ms** | **7,1 MB** |
| Bun | 136 ms | 28 MB |
| Python | 278 ms | 12 MB |

## Só ligar e imprimir

Quanto demora pra o programa abrir, imprimir `olá` e fechar. É o que pesa em scripts curtos e em comandos de terminal.

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Go | 1,2 ms | 1,8 MB |
| **Jabu** | **1,3 ms** | **1,2 MB** |
| C (gcc -O2) | 1,3 ms | 1,2 MB |
| Bun | 4,0 ms | 13 MB |
| Python | 14 ms | 11 MB |
| Node | 25 ms | 36 MB |

O executável da Jabu desses testes tem uns 17 KB. O do Go tem uns 2 MB.

## O que dá pra tirar disso

- A Jabu fica perto do Go e bem à frente de Node, Bun e Python, gastando pouca memória.
- C puro ainda é mais rápido. A Jabu confere coisas que o C não confere, como posição fora da lista, e ainda tem espaço pra melhorar.
- Na lista grande a Jabu usou mais memória que C e Go. A lista cresce aos poucos com `add`, e isso deixa uma sobra.
- Medidas em outra máquina dão outros números, mas a ordem costuma se manter.

## Rodando na sua máquina

Os programas e o script ficam na pasta [`bench`](https://github.com/jabulang/jabu/tree/main/bench) do repositório. O script usa as linguagens que você tiver instaladas e pula as outras:

```bash
git clone https://github.com/jabulang/jabu
cd jabu
python3 bench/rodar.py
```

Antes de medir, ele confere se todas as linguagens imprimiram a mesma resposta. Se alguma der diferente, ele para, porque aí os programas não estariam fazendo o mesmo trabalho. O resultado fica em `bench/resultado.md`.
