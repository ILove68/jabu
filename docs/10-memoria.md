# Memória

Na Jabu você não precisa liberar memória. Um **coletor de lixo** (GC) acha o que não é mais
usado e reaproveita aquele espaço.

## Como funciona

- **Mark-sweep conservador:** quando chega a hora, o GC olha a pilha e os registradores, marca tudo
  que ainda dá para alcançar e libera o resto.
- **Blocos por tamanho:** objetos pequenos ficam em blocos de 64 KB separados por tamanho, o que deixa
  alocar quase tão rápido quanto empilhar. Objetos grandes (acima de 2 KB) ganham espaço próprio.
- **Ritmo:** uma coleta acontece quando a memória em uso dobra desde a anterior (como o `GOGC=100` do Go),
  com um mínimo de 4 MB. Programas pequenos quase nunca coletam.

## Na prática

Um laço de 3 milhões de voltas criando textos novos fica em cerca de 13 MB.
Um servidor `std/http` atendendo milhares de requisições fica parado em uns 2,5 MB.

## O que isso significa para você

- Crie textos, listas e structs à vontade. Eles somem sozinhos quando ninguém mais usa.
- Listas e mapas são valores: passar para uma função entrega uma cópia, então ninguém mexe nos seus dados por trás.
- Não existe `null` para dar erro de acesso: o que pode faltar é `T?`, e o compilador cobra.
