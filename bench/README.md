# Bench

Os mesmos programas em Jabu, C, Go, Node, Bun e Python, e um script que mede tempo e memória de cada um.

```bash
python3 bench/rodar.py            # tudo
python3 bench/rodar.py fib mapa   # só alguns
```

Antes de medir, o script confere se todas as linguagens deram a mesma resposta. As que não estiverem instaladas são puladas. O resultado fica em `resultado.md` e `resultado.json`, e o da página do site está em [docs/guias/desempenho.md](../docs/guias/desempenho.md).
