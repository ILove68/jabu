Máquina: Intel(R) Xeon(R) Processor @ 2.10GHz, 2 núcleos, Linux x86_64. Mediana de 10 voltas.


### fib(35): chamadas de função

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Jabu | 60.6 ms | 1.4 MB |
| C (gcc -O2) | 28.4 ms | 1.6 MB |
| Go | 63.2 ms | 1.8 MB |
| Node | 162.7 ms | 39.4 MB |
| Bun | 101.3 ms | 20.5 MB |
| Bun compilado | 101.8 ms | 19.5 MB |
| Python | 1323.3 ms | 10.9 MB |


### primos até 10 milhões: laços e lista

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Jabu | 65.4 ms | 10.9 MB |
| C (gcc -O2) | 57.4 ms | 11.2 MB |
| Go | 63.0 ms | 11.6 MB |
| Node | 345.0 ms | 116.5 MB |
| Bun | 313.2 ms | 101.3 MB |
| Bun compilado | 299.1 ms | 104.0 MB |
| Python | 2346.8 ms | 87.0 MB |


### 1 milhão de textos num mapa

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Jabu | 92.1 ms | 3.8 MB |
| C (gcc -O2) | 85.5 ms | 2.1 MB |
| Go | 100.3 ms | 6.9 MB |
| Node | 112.3 ms | 42.5 MB |
| Bun | 155.0 ms | 29.4 MB |
| Bun compilado | 164.8 ms | 28.9 MB |
| Python | 345.7 ms | 11.5 MB |


### só ligar e imprimir

| Linguagem | Tempo | Memória |
|---|---:|---:|
| Jabu | 1.2 ms | 1.3 MB |
| C (gcc -O2) | 1.4 ms | 1.3 MB |
| Go | 1.4 ms | 1.8 MB |
| Node | 29.8 ms | 36.5 MB |
| Bun | 4.4 ms | 14.4 MB |
| Bun compilado | 4.0 ms | 12.7 MB |
| Python | 15.4 ms | 10.9 MB |


Versões: Jabu jabu 1.12.0, C (gcc -O2) gcc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, Go go version go1.24.7 linux/amd64, Node v22.23.5, Bun 1.4.4, Bun compilado 1.4.4, Python Python 3.13.18
