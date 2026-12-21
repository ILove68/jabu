# std/time: relógio e espera

```
import "std/time"
```

| Função | Devolve | O que faz |
|---|---|---|
| `time.now()` | `int` | milissegundos desde 1/1/1970 (UTC) |
| `time.since(inicio)` | `int` | milissegundos desde `inicio` |
| `time.sleep(ms)` | | espera `ms` milissegundos |
| `time.format(ms)` | `str` | `"2026-12-21 13:03:11"` em UTC |

## Exemplo: medindo tempo

```jabu
import "std/time"

fn fib(n: int): int {
    if n < 2 {
        return n
    }
    return fib(n - 1) + fib(n - 2)
}

fn main() {
    let inicio = time.now()
    print(fib(32))
    print("levou {time.since(inicio)} ms")
}
```

## Exemplo: contagem regressiva

```jabu
import "std/time"

fn main() {
    for i in 1 to 3 {
        print(4 - i)
        time.sleep(1000)
    }
    print("já! {time.format(time.now())}")
}
```
