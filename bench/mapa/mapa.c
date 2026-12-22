/* Sem biblioteca: uma tabela hash simples, como um programador C faria. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VAGAS 16384

typedef struct { char *chave; long valor; } Vaga;

static unsigned long hash(const char *s) {
    unsigned long h = 5381;
    while (*s) h = h * 33 + (unsigned char)*s++;
    return h;
}

int main(void) {
    Vaga *tabela = calloc(VAGAS, sizeof(Vaga));
    long quantas = 0;
    char chave[32];
    for (long i = 1; i <= 1000000; i++) {
        snprintf(chave, sizeof chave, "item%ld", i % 5000);
        unsigned long v = hash(chave) % VAGAS;
        while (tabela[v].chave && strcmp(tabela[v].chave, chave) != 0) v = (v + 1) % VAGAS;
        if (!tabela[v].chave) { tabela[v].chave = strdup(chave); quantas++; }
        tabela[v].valor += i;
    }
    long soma = 0;
    for (long v = 0; v < VAGAS; v++)
        if (tabela[v].chave) soma += tabela[v].valor % 1000;
    printf("%ld %ld\n", quantas, soma);
    return 0;
}
