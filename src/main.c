#include <stdio.h>

int main(int argc, char **argv) {
    if (argc < 2) {
        printf("uso: jabu <arquivo>\n");
        return 1;
    }

    FILE *arquivo = fopen(argv[1], "rb");
    if (arquivo == NULL) {
        printf("erro: não consegui abrir %s\n", argv[1]);
        return 1;
    }

    int c;
    while ((c = fgetc(arquivo)) != EOF) {
        putchar(c);
    }

    fclose(arquivo);
    return 0;
}