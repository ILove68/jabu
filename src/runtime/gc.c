/* The Jabu garbage collector.
 *
 * Every program built by Jabu carries this code. Memory for text, lists and maps comes from
 * jabu_gc_alloc, and nobody frees it by hand: when the program has allocated as much again as
 * was alive after the last collection, the collector finds what the program can still reach
 * and reuses the rest.
 *
 * It is a conservative mark-and-sweep collector:
 * - The roots are the C stack and the registers (saved with setjmp). Any word there that
 *   points into an object, even into its middle, keeps that object alive.
 * - Objects are scanned word by word in the same way, so lists of lists, maps of text and so
 *   on stay alive.
 * - Small objects (up to 2 KB) live in 64 KB spans of objects of one size. Bigger objects get
 *   a span of their own, and go back to the system when they are no longer used.
 * - Text, bytes and lists of numbers or bools hold no pointers. They are allocated "atomic"
 *   (jabu_gc_alloc_atomic): kept alive like the rest, but never scanned, which makes collections
 *   faster and keeps a number that looks like an address from holding memory by accident.
 *
 * Edit this file, not gc_runtime.h: `make runtime` turns it into the C strings codegen.c writes.
 */
#ifndef JABU_RUNTIME
#include "editor.h"
#endif


#include <setjmp.h>

#define JABU_SPAN_SIZE (64 * 1024)
#define JABU_LARGE 2048
#define JABU_CLASSES 12

static const uint32_t jabu_class_size[JABU_CLASSES] = { 16, 32, 48, 64, 96, 128, 192, 256, 512, 768, 1024, 2048 };

typedef struct {
    char *start;
    size_t length;
    uint32_t size;       /* object size; for a big object, its whole length */
    uint32_t count;      /* objects in the span */
    uint8_t *state;      /* per object: bit 0 = in use, bit 1 = marked, bit 2 = holds no pointers */
    int big;
} JabuSpan;

static JabuSpan *jabu_spans = NULL;
static size_t jabu_span_count = 0;
static size_t jabu_span_capacity = 0;
static void *jabu_free_list[JABU_CLASSES];
static size_t jabu_allocated = 0;      /* bytes given out since the last collection */
static size_t jabu_live = 0;           /* bytes alive after the last collection */
static size_t jabu_next_collection = 1024 * 1024;
static char *jabu_stack_base = NULL;
static void **jabu_mark_stack = NULL;
static size_t jabu_mark_count = 0;
static size_t jabu_mark_capacity = 0;
static int jabu_collecting = 0;

static inline void jabu_gc_init(void *stack_base) {
    jabu_stack_base = (char *)stack_base;
}

static void *jabu_system_alloc(size_t size) {
    void *memory = malloc(size);
    if (memory == NULL) jabu_panic("out of memory");
    return memory;
}

static int jabu_class_of(size_t size) {
    if (size <= 64) return size <= 16 ? 0 : (int)((size - 1) / 16);   /* 16, 32, 48, 64 */
    for (int c = 4; c < JABU_CLASSES; c++) {
        if (size <= jabu_class_size[c]) return c;
    }
    return -1;
}

/* Spans are kept sorted by address, to find the span of any pointer with a binary search. */
static JabuSpan *jabu_add_span(char *start, size_t length, uint32_t size, uint32_t count, int big) {
    if (jabu_span_count == jabu_span_capacity) {
        size_t capacity = jabu_span_capacity == 0 ? 64 : jabu_span_capacity * 2;
        JabuSpan *spans = realloc(jabu_spans, capacity * sizeof(JabuSpan));
        if (spans == NULL) jabu_panic("out of memory");
        jabu_spans = spans;
        jabu_span_capacity = capacity;
    }
    size_t at = jabu_span_count;
    while (at > 0 && jabu_spans[at - 1].start > start) at--;
    memmove(&jabu_spans[at + 1], &jabu_spans[at], (jabu_span_count - at) * sizeof(JabuSpan));
    jabu_span_count++;
    JabuSpan *span = &jabu_spans[at];
    span->start = start;
    span->length = length;
    span->size = size;
    span->count = count;
    span->big = big;
    span->state = jabu_system_alloc(count);
    memset(span->state, 0, count);
    return span;
}

static JabuSpan *jabu_find_span(const char *pointer) {
    size_t low = 0;
    size_t high = jabu_span_count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        JabuSpan *span = &jabu_spans[middle];
        if (pointer < span->start) {
            high = middle;
        } else if (pointer >= span->start + span->length) {
            low = middle + 1;
        } else {
            return span;
        }
    }
    return NULL;
}

/* The object a pointer points into, or -1. */
static long jabu_object_of(JabuSpan *span, const char *pointer) {
    size_t index = span->big ? 0 : (size_t)(pointer - span->start) / span->size;
    if (index >= span->count || !(span->state[index] & 1)) return -1;
    return (long)index;
}

static void jabu_push_mark(void *object) {
    if (jabu_mark_count == jabu_mark_capacity) {
        size_t capacity = jabu_mark_capacity == 0 ? 1024 : jabu_mark_capacity * 2;
        void **stack = realloc(jabu_mark_stack, capacity * sizeof(void *));
        if (stack == NULL) jabu_panic("out of memory");
        jabu_mark_stack = stack;
        jabu_mark_capacity = capacity;
    }
    jabu_mark_stack[jabu_mark_count++] = object;
}

/* Marks every object pointed to from the words between start and end. */
static void jabu_scan(const char *start, const char *end) {
    uintptr_t first = ((uintptr_t)start + sizeof(void *) - 1) & ~(uintptr_t)(sizeof(void *) - 1);
    for (const char *p = (const char *)first; p + sizeof(void *) <= end; p += sizeof(void *)) {
        char *candidate;
        memcpy(&candidate, p, sizeof(candidate));
        if (jabu_span_count == 0 || candidate < jabu_spans[0].start) continue;
        JabuSpan *span = jabu_find_span(candidate);
        if (span == NULL) continue;
        long index = jabu_object_of(span, candidate);
        if (index < 0 || (span->state[index] & 2)) continue;
        span->state[index] |= 2;
        if (span->state[index] & 4) continue;   /* atomic: nothing inside to follow */
        jabu_push_mark(span->start + (size_t)index * (span->big ? 0 : span->size));
    }
}

static void jabu_mark_from_stack(void) {
    jmp_buf registers;
    setjmp(registers);
    volatile char here = 0;
    const char *top = (const char *)&here;
    const char *low = top < jabu_stack_base ? top : jabu_stack_base;
    const char *high = top < jabu_stack_base ? jabu_stack_base : top;
    jabu_scan((const char *)&registers, (const char *)&registers + sizeof(registers));
    jabu_scan(low, high + sizeof(void *));

    while (jabu_mark_count > 0) {
        char *object = jabu_mark_stack[--jabu_mark_count];
        JabuSpan *span = jabu_find_span(object);
        size_t size = span->big ? span->length : span->size;
        jabu_scan(object, object + size);
    }
}

static void jabu_sweep(void) {
    for (int c = 0; c < JABU_CLASSES; c++) jabu_free_list[c] = NULL;
    jabu_live = 0;
    size_t kept = 0;
    for (size_t s = 0; s < jabu_span_count; s++) {
        JabuSpan *span = &jabu_spans[s];
        if (span->big) {
            if (span->state[0] & 2) {
                span->state[0] &= (uint8_t)~2;
                jabu_live += span->length;
                jabu_spans[kept++] = *span;
            } else {
                free(span->start);
                free(span->state);
            }
            continue;
        }
        int c = jabu_class_of(span->size);
        for (uint32_t i = 0; i < span->count; i++) {
            char *object = span->start + (size_t)i * span->size;
            if (span->state[i] & 2) {
                span->state[i] &= (uint8_t)~2;
                jabu_live += span->size;
            } else {
                span->state[i] = 0;
                *(void **)object = jabu_free_list[c];
                jabu_free_list[c] = object;
            }
        }
        jabu_spans[kept++] = *span;
    }
    jabu_span_count = kept;
}

static void jabu_collect(void) {
    if (jabu_stack_base == NULL || jabu_collecting) return;
    jabu_collecting = 1;
    jabu_mark_from_stack();
    jabu_sweep();
    jabu_allocated = 0;
    /* Like Go's GOGC=100: the next collection when the heap has doubled. */
    jabu_next_collection = jabu_live > 1024 * 1024 ? jabu_live : 1024 * 1024;
    jabu_collecting = 0;
}

/* The span the last small object came from: objects popped one after the other from a free
   list are almost always neighbours, so this saves a binary search on most allocations. */
static JabuSpan *jabu_last_span = NULL;

static void *jabu_gc_alloc_flags(size_t size, uint8_t flags) {
    if (size == 0) size = 1;
    if (jabu_allocated >= jabu_next_collection) {
        jabu_collect();
        jabu_last_span = NULL;
    }

    int c = jabu_class_of(size);
    if (c < 0) {
        char *memory = jabu_system_alloc(size);
        memset(memory, 0, size);
        JabuSpan *span = jabu_add_span(memory, size, (uint32_t)(size > UINT32_MAX ? UINT32_MAX : size), 1, 1);
        span->state[0] = (uint8_t)(1 | flags);
        jabu_allocated += size;
        jabu_last_span = NULL;
        return memory;
    }

    if (jabu_free_list[c] == NULL) {
        uint32_t object_size = jabu_class_size[c];
        uint32_t count = JABU_SPAN_SIZE / object_size;
        char *memory = jabu_system_alloc((size_t)count * object_size);
        jabu_add_span(memory, (size_t)count * object_size, object_size, count, 0);
        jabu_last_span = NULL;
        for (uint32_t i = count; i > 0; i--) {
            char *object = memory + (size_t)(i - 1) * object_size;
            *(void **)object = jabu_free_list[c];
            jabu_free_list[c] = object;
        }
    }

    char *object = jabu_free_list[c];
    jabu_free_list[c] = *(void **)object;
    JabuSpan *span = jabu_last_span;
    if (span == NULL || object < span->start || object >= span->start + span->length) {
        span = jabu_find_span(object);
        jabu_last_span = span;
    }
    span->state[(size_t)(object - span->start) / span->size] = (uint8_t)(1 | flags);
    memset(object, 0, jabu_class_size[c]);
    jabu_allocated += jabu_class_size[c];
    return object;
}

static void *jabu_gc_alloc(size_t size) {
    return jabu_gc_alloc_flags(size, 0);
}

/* For memory that holds no pointers: text, bytes, lists of numbers. */
static void *jabu_gc_alloc_atomic(size_t size) {
    return jabu_gc_alloc_flags(size, 4);
}

static void *jabu_gc_realloc_flags(void *old, size_t size, uint8_t flags) {
    size_t old_size = 0;
    if (old != NULL) {
        JabuSpan *span = jabu_find_span(old);
        if (span != NULL) {
            old_size = span->big ? span->length : span->size;
            long index = jabu_object_of(span, old);
            if (index >= 0) flags = (uint8_t)(span->state[index] & 4);   /* keeps what the old one was */
        }
    }
    char *memory = jabu_gc_alloc_flags(size, flags);
    if (old != NULL) {
        size_t kept = old_size < size ? old_size : size;
        memcpy(memory, old, kept);
    }
    return memory;
}

static void *jabu_gc_realloc(void *old, size_t size) {
    return jabu_gc_realloc_flags(old, size, 0);
}

static void *jabu_gc_realloc_atomic(void *old, size_t size) {
    return jabu_gc_realloc_flags(old, size, 4);
}
