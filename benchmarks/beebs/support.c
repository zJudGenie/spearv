#include <stdint.h>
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

__attribute__((optimize("O2", "no-tree-loop-distribute-patterns")))
void* memcpy(void* dest, const void* src, size_t len) {
    char *d = (char*)dest;
    const char *s = (const char*)src;
    if (len >= 16 && (((uintptr_t)d & 7) == ((uintptr_t)s & 7))) {
        while (((uintptr_t)d & 7) != 0) {
            *d++ = *s++;
            len--;
        }
        uint64_t *dw = (uint64_t*)d;
        const uint64_t *sw = (const uint64_t*)s;
        while (len >= 32) {
            dw[0] = sw[0];
            dw[1] = sw[1];
            dw[2] = sw[2];
            dw[3] = sw[3];
            dw += 4;
            sw += 4;
            len -= 32;
        }
        while (len >= 8) {
            *dw++ = *sw++;
            len -= 8;
        }
        d = (char*)dw;
        s = (const char*)sw;
    }
    while (len--) {
        *d++ = *s++;
    }
    return dest;
}

__attribute__((optimize("O2", "no-tree-loop-distribute-patterns")))
void* memset(void* dest, int byte, size_t len) {
    unsigned char *d = (unsigned char*)dest;
    unsigned char b = (unsigned char)byte;
    if (len >= 16) {
        uint64_t w = b;
        w |= w << 8;
        w |= w << 16;
        w |= w << 32;
        while (((uintptr_t)d & 7) != 0) {
            *d++ = b;
            len--;
        }
        uint64_t *dw = (uint64_t*)d;
        while (len >= 32) {
            dw[0] = w;
            dw[1] = w;
            dw[2] = w;
            dw[3] = w;
            dw += 4;
            len -= 32;
        }
        while (len >= 8) {
            *dw++ = w;
            len -= 8;
        }
        d = (unsigned char*)dw;
    }
    while (len--) {
        *d++ = b;
    }
    return dest;
}

__attribute__((optimize("O2", "no-tree-loop-distribute-patterns")))
int memcmp(const void* s1, const void* s2, size_t len) {
    const unsigned char *p1 = (const unsigned char*)s1;
    const unsigned char *p2 = (const unsigned char*)s2;
    if (len >= 16 && (((uintptr_t)p1 & 7) == ((uintptr_t)p2 & 7))) {
        while (((uintptr_t)p1 & 7) != 0) {
            if (*p1 != *p2) {
                return *p1 < *p2 ? -1 : 1;
            }
            p1++;
            p2++;
            len--;
        }
        const uint64_t *w1 = (const uint64_t*)p1;
        const uint64_t *w2 = (const uint64_t*)p2;
        while (len >= 8) {
            if (*w1 != *w2) {
                break;
            }
            w1++;
            w2++;
            len -= 8;
        }
        p1 = (const unsigned char*)w1;
        p2 = (const unsigned char*)w2;
    }
    while (len--) {
        if (*p1 != *p2) {
            return *p1 < *p2 ? -1 : 1;
        }
        p1++;
        p2++;
    }
    return 0;
}

__attribute__((optimize("O2", "no-tree-loop-distribute-patterns")))
size_t strlen(const char *s) {
    const char *p = s;
    while (((uintptr_t)p & 7) != 0) {
        if (*p == '\0') {
            return (size_t)(p - s);
        }
        p++;
    }
    const uint64_t *w = (const uint64_t*)p;
    for (;;) {
        uint64_t v = *w;
        if ((v - 0x0101010101010101ULL) & ~v & 0x8080808080808080ULL) {
            p = (const char*)w;
            while (*p != '\0') {
                p++;
            }
            return (size_t)(p - s);
        }
        w++;
    }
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
