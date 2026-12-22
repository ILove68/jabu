#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

int main(void) {
    long limite = 10000000;
    bool *composto = calloc(limite + 1, sizeof(bool));
    long total = 0;
    for (long i = 2; i <= limite; i++) {
        if (!composto[i]) {
            total++;
            for (long j = i * i; j <= limite; j += i) composto[j] = true;
        }
    }
    printf("%ld\n", total);
    free(composto);
    return 0;
}
