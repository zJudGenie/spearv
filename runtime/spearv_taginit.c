/*
 * One-time SPEAR-V Tag Store initializer for Linux userspace.
 * Intended to be run once at boot / session start rather than per-enclave.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define TAGRESET 10

#ifndef SPEARV_TAG_MODE
#define SPEARV_TAG_MODE 2 /* MTAG64 */
#endif

#ifndef SPEARV_TAG_CTRL_FLAGS
#define SPEARV_TAG_CTRL_FLAGS 0x10ULL /* all hardware checks active */
#endif

static inline uint64_t get_cycles(void) {
    uint64_t cycle;
    asm volatile("rdcycle %0" : "=r"(cycle));
    return cycle;
}

static inline uint64_t sm_call3(uint64_t id, uint64_t arg1, uint64_t arg2) {
    register uint64_t a0 asm("a0") = id;
    register uint64_t a1 asm("a1") = arg1;
    register uint64_t a2 asm("a2") = arg2;
    asm volatile(".word 0x7b" : "+r"(a0) : "r"(a1), "r"(a2) : "memory");
    return a0;
}

int main(int argc, char **argv) {
    uint64_t mode = SPEARV_TAG_MODE;
    uint64_t flags = SPEARV_TAG_CTRL_FLAGS;
    if (argc >= 2) {
        mode = strtoull(argv[1], NULL, 0);
    }
    if (argc >= 3) {
        flags = strtoull(argv[2], NULL, 0);
    }

    uint64_t t0 = get_cycles();
    uint64_t active_mode = sm_call3(TAGRESET, mode, flags);
    uint64_t cyc_tagreset = get_cycles() - t0;

    if (active_mode != mode) {
        fprintf(stderr, "FAIL: TAGRESET(%lu, 0x%lx) returned mode=%lu\n",
                (unsigned long)mode, (unsigned long)flags,
                (unsigned long)active_mode);
        return 1;
    }

    printf("[SPEARV-TAGINIT] Mode=%lu Flags=0x%lx TAGRESET=%lu cyc\n",
           (unsigned long)active_mode, (unsigned long)flags,
           (unsigned long)cyc_tagreset);
    return 0;
}
