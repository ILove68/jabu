# Memória

Em Jabu você não precisa liberar memória. Quando um texto, lista ou struct não é mais usado por ninguém, a Jabu percebe e reaproveita aquele espaço sozinha. Isso se chama coletor de lixo, e é a mesma ideia do Go, do Java e do JavaScript.

## Como ela faz isso

De tempos em tempos a Jabu olha o que o programa ainda consegue alcançar, a partir das variáveis que estão em uso, e marca tudo. O que não foi marcado não tem mais como ser usado, então volta a ser espaço livre.

Ela faz essa limpeza quando a memória em uso dobra desde a última vez. Programas pequenos quase nunca precisam limpar nada.

## Quanto gasta

Um teste que dá 3 milhões de voltas criando texto, lista e mapa em cada uma fica em uns 13 MB. Uma API com `jabu/http` atendendo milhares de requisições fica parada em uns 2,5 MB.

## O que isso muda pra você

Nada, e é essa a ideia. Cria o que precisar, quantas vezes precisar. Você não precisa de `free`, de `delete` nem de se preocupar com vazamento.
