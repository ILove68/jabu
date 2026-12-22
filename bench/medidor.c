/* Roda um programa e diz quanto tempo levou e o pico de memória dele.
   É em C, e não em Python, porque a memória contada inclui a de quem lança:
   lançando de um processo pequeno, sobra só a do programa medido.
   Uso: medidor programa [argumentos...]  ->  imprime "segundos kb" no stderr */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/wait.h>

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    pid_t pid = fork();
    if (pid == 0) {
        execvp(argv[1], argv + 1);
        _exit(127);
    }
    int status;
    struct rusage uso;
    wait4(pid, &status, 0, &uso);
    clock_gettime(CLOCK_MONOTONIC, &b);
    double s = (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9;
    fprintf(stderr, "%.6f %ld\n", s, uso.ru_maxrss);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
