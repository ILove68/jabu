# jabu/time: relógio e espera

```
import jabu/time
```

| Função | O que faz |
|---|---|
| `time.now()` | a hora atual, em milissegundos desde 1970 |
| `time.clock()` | um relógio pra medir tempo, em milissegundos |
| `time.since(inicio)` | quantos milissegundos passaram desde `inicio` |
| `time.sleep(ms)` | espera esse tempo |
| `time.format(ms)` | a data e a hora como texto: `2026-12-21 13:03:11` |

O horário do `format` é UTC, que é o de Brasília mais 3 horas.

## Medindo quanto tempo algo leva

```jabu
import jabu/time

fn contar(n: int): int {
    var total = 0
    for i in 1 to n {
        total = total + i % 7
    }
    return total
}

fn main() {
    let inicio = time.clock()
    print(contar(5000000))
    print("levou {time.since(inicio)} ms")
}
```

Pra medir, use `time.clock()` em vez de `time.now()`. O `now` segue a hora do sistema, e se ela for acertada no meio (o computador sincroniza sozinho, ou alguém muda), a conta sai errada. O `clock` só anda pra frente. O número dele não é uma data, então serve só pra fazer conta com o `since`.

## Contagem regressiva

```jabu
import jabu/time

fn main() {
    var n = 3
    while n > 0 {
        print(n)
        time.sleep(1000)
        n = n - 1
    }
    print("já!")
}
```
