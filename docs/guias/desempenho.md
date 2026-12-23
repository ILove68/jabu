<!-- description: Quanto a Jabu gasta de tempo e memória, comparada com C, Go, Node, Bun e Python, nos mesmos programas. Dá pra rodar o teste na sua máquina. -->
# Desempenho

A Jabu vira C e é compilada com o gcc antes de rodar, então o que roda é um executável nativo, sem máquina virtual e sem JIT. Pra ver na prática quanto isso rende, a gente escreveu os mesmos programas em Jabu, C, Go, Node, Bun e Python e mediu.

```destaques
22x | mais rápida que o Python chamando funções
2,7x | mais rápida que o Node chamando funções
28x | menos memória que o Node no mesmo teste
1,2 ms | pra ligar, empatada com o C e o Go
```

Os resultados são de uma máquina Linux com Intel Xeon de 2,1 GHz e 2 núcleos, com a Jabu 1.12. O tempo é a mediana de 10 voltas e a memória é o pico que o programa usou. **Barra menor é melhor** nos dois.

As linguagens aparecem sempre na mesma ordem, com o C primeiro. Ele é o teto: a Jabu vira C, e o mesmo gcc compila os dois. O "Bun compilado" é o mesmo JavaScript transformado num executável só, com `bun build --compile`.

## fib(35): chamadas de função

Calcula Fibonacci do jeito recursivo, que faz uns 30 milhões de chamadas de função.

```barras
Tempo | Memória
C (gcc -O2) | 28 ms | 1,6 MB
Jabu | 61 ms | 1,4 MB
Go | 63 ms | 1,8 MB
Bun compilado | 102 ms | 20 MB
Bun | 101 ms | 20 MB
Node | 163 ms | 39 MB
Python | 1323 ms | 11 MB
```

O C ganha aqui porque o gcc transforma parte da recursão num laço. A Jabu confere se cada soma estourou o tamanho do número, e essa conferência impede o truque. O Go fica no mesmo lugar que a Jabu.

## Primos até 10 milhões: laços e lista

O crivo de Eratóstenes, com uma lista de 10 milhões de posições criada de uma vez (`[false].repeat(n)` na Jabu, `make` no Go, `[False] * n` no Python).

```barras
Tempo | Memória
C (gcc -O2) | 57 ms | 11 MB
Jabu | 65 ms | 11 MB
Go | 63 ms | 12 MB
Bun compilado | 299 ms | 104 MB
Bun | 313 ms | 101 MB
Node | 345 ms | 117 MB
Python | 2347 ms | 87 MB
```

C, Go e Jabu ficam juntos e gastam a mesma memória. O que sobra de diferença é a Jabu conferir se cada posição existe na lista, coisa que o C não faz.

## 1 milhão de textos num mapa

Monta um texto novo em cada volta e soma num mapa com 5 mil chaves.

```barras
Tempo | Memória
C (gcc -O2) | 86 ms | 2,1 MB
Jabu | 92 ms | 3,8 MB
Go | 100 ms | 6,9 MB
Bun compilado | 165 ms | 29 MB
Bun | 155 ms | 29 MB
Node | 112 ms | 43 MB
Python | 346 ms | 12 MB
```

O C daqui usa uma tabela feita à mão só pra esse caso. A Jabu fica colada nele e passa o Go, com quase metade da memória.

## Só ligar e imprimir

Quanto demora pra o programa abrir, imprimir `olá` e fechar. É o que pesa em scripts curtos e em comandos de terminal.

```barras
Tempo | Memória
C (gcc -O2) | 1,4 ms | 1,3 MB
Jabu | 1,2 ms | 1,3 MB
Go | 1,4 ms | 1,8 MB
Bun compilado | 4,0 ms | 13 MB
Bun | 4,4 ms | 14 MB
Node | 30 ms | 37 MB
Python | 15 ms | 11 MB
```

Abaixo de 2 ms é empate: é o tempo que o sistema leva pra abrir qualquer programa. A diferença que conta aqui é pro Node e pro Python, que carregam muita coisa antes de começar.

## Dá pra Jabu ser mais rápida que o C?

Não de verdade. A Jabu vira C, então o melhor possível é empatar. Quando a Jabu ou o Go aparecem com 0,1 ms a menos que o C, é variação da medida, não vitória: rode de novo e a ordem troca.

O que a Jabu entrega é chegar perto desse teto escrevendo como num script, e ainda com conferências que o C deixa passar: conta que estoura, posição que não existe na lista e memória liberada sozinha.

## O que melhorou na 1.12

- As contas usam a conferência de estouro do próprio processador, que custa quase nada.
- O coletor de lixo não varre mais textos e listas de números, que não guardam ponteiros. As coletas ficaram mais rápidas e gastam menos memória.
- Número virando texto (`"item{i}"`) não passa mais pelo `printf`.
- `[valor].repeat(n)` cria uma lista grande de uma vez, sem crescer aos poucos.

No mapa, a Jabu foi de 119 ms e 7,1 MB pra 92 ms e 3,8 MB. Nos primos, de 91 ms e 34 MB pra 65 ms e 11 MB.

## Rodando na sua máquina

Os programas e o script ficam na pasta [`bench`](https://github.com/jabulang/jabu/tree/main/bench) do repositório. O script usa as linguagens que você tiver instaladas e pula as outras:

```bash
git clone https://github.com/jabulang/jabu
cd jabu
python3 bench/rodar.py
```

Antes de medir, ele confere se todas as linguagens imprimiram a mesma resposta. Se alguma der diferente, ele para, porque aí os programas não estariam fazendo o mesmo trabalho. O resultado fica em `bench/resultado.md`.
