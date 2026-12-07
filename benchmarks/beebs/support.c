#include "support.h"

void initialise_board(void) {
}

__attribute__((weak)) void initialise_benchmark(void) {
}

__attribute__((weak)) int verify_benchmark(int unused) {
    (void)unused;
    return 1;
}

void start_trigger(void) {
}

void stop_trigger(void) {
}

void* memcpy(void* dest, const void* src, size_t len) {
    char *d = (char*)dest;
    const char *s = (const char*)src;
    for (size_t i = 0; i < len; i++) {
        d[i] = s[i];
    }
    return dest;
}

void* memset(void* dest, int byte, size_t len) {
    char *d = (char*)dest;
    for (size_t i = 0; i < len; i++) {
        d[i] = (char)byte;
    }
    return dest;
}

int memcmp(const void* s1, const void* s2, size_t len) {
    const unsigned char *p1 = (const unsigned char*)s1;
    const unsigned char *p2 = (const unsigned char*)s2;
    for (size_t i = 0; i < len; i++) {
        if (p1[i] != p2[i]) {
            return p1[i] < p2[i] ? -1 : 1;
        }
    }
    return 0;
}

size_t strlen(const char *s) {
    size_t len = 0;
    while (*s++) len++;
    return len;
}

static unsigned long int rand_next = 1;

int rand(void) {
    rand_next = rand_next * 1103515245 + 12345;
    return ((unsigned int)(rand_next / 65536) % 32768);
}

void srand(unsigned int seed) {
    rand_next = seed;
}

static char g_heap[64 * 1024] __attribute__((aligned(64)));
static size_t g_heap_idx = 0;

void *malloc(size_t size) {
    size = (size + 7) & ~7;
    if (g_heap_idx + size > sizeof(g_heap)) {
        return NULL;
    }
    void *p = &g_heap[g_heap_idx];
    g_heap_idx += size;
    return p;
}

void free(void *ptr) {
    (void)ptr;
}

void reset_heap(void) {
    g_heap_idx = 0;
}
