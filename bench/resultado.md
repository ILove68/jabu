Máquina: Intel(R) Xeon(R) Processor @ 2.10GHz, 2 núcleos, Linux x86_64. Mediana de 10 voltas.


### fib(35): chamadas de função

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Jabu | 66.2 ms | 1.7 MB |
| C (gcc -O2) | 28.1 ms | 1.6 MB |
| Go | 66.2 ms | 1.8 MB |
| Node | 131.3 ms | 39.3 MB |
| Bun | 109.3 ms | 19.0 MB |
| Python | 1151.9 ms | 11.0 MB |


### primos até 10 milhões: laços e lista

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Jabu | 91.1 ms | 34.2 MB |
| C (gcc -O2) | 53.9 ms | 11.2 MB |
| Go | 63.5 ms | 11.6 MB |
| Node | 230.8 ms | 116.5 MB |
| Bun | 208.7 ms | 105.0 MB |
| Python | 2130.5 ms | 87.1 MB |


### 1 milhão de textos num mapa

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Jabu | 119.4 ms | 7.1 MB |
| C (gcc -O2) | 100.7 ms | 2.1 MB |
| Go | 87.3 ms | 6.9 MB |
| Node | 103.4 ms | 42.4 MB |
| Bun | 136.1 ms | 27.5 MB |
| Python | 278.2 ms | 11.5 MB |


### só ligar e imprimir

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Jabu | 1.3 ms | 1.2 MB |
| C (gcc -O2) | 1.3 ms | 1.2 MB |
| Go | 1.2 ms | 1.8 MB |
| Node | 25.1 ms | 36.4 MB |
| Bun | 4.0 ms | 13.1 MB |
| Python | 14.4 ms | 10.9 MB |


Versões: Jabu jabu 1.7.0, C (gcc -O2) gcc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, Go go version go1.24.7 linux/amd64, Node v22.23.5, Bun 1.4.4, Python Python 3.13.18
