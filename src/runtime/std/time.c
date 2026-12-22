/* std/time: the clock. */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif


#include <time.h>

#ifdef _WIN32
typedef struct { unsigned long low; unsigned long high; } JabuFileTime;
void GetSystemTimeAsFileTime(JabuFileTime *time);
void Sleep(unsigned long milliseconds);
unsigned long long GetTickCount64(void);
#endif

static int64_t jabu_std__time__now(void) {
#ifdef _WIN32
    JabuFileTime now;
    GetSystemTimeAsFileTime(&now);
    uint64_t ticks = ((uint64_t)now.high << 32) | now.low;   /* 100 ns since 1601 */
    return (int64_t)(ticks / 10000 - 11644473600000ULL);
#else
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
#endif
}

/* Milliseconds from a clock that only goes forward: it doesn't jump when
   someone changes the system time, so it's the one for measuring. */
static int64_t jabu_std__time__clock(void) {
#ifdef _WIN32
    return (int64_t)GetTickCount64();
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
#endif
}

static void jabu_std__time__sleep(int64_t milliseconds) {
    fflush(stdout);   /* what was printed shows up while the program waits (bot and server logs) */
    if (milliseconds <= 0) return;
#ifdef _WIN32
    Sleep((unsigned long)milliseconds);
#else
    struct timespec wait = { (time_t)(milliseconds / 1000), (long)(milliseconds % 1000) * 1000000 };
    nanosleep(&wait, NULL);
#endif
}

/* "2026-12-21 13:45:10" in UTC. */
static const char *jabu_std__time__format_utc(int64_t milliseconds) {
    time_t seconds = (time_t)(milliseconds / 1000);
    struct tm *parts = gmtime(&seconds);
    char *text = jabu_alloc(32);
    if (parts == NULL || strftime(text, 32, "%Y-%m-%d %H:%M:%S", parts) == 0) return "";
    return text;
}
