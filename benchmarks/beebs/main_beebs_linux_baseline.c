/*
 * Baseline Linux Userspace Runner for BEEBS Benchmarks
 *
 * Runs each BEEBS benchmark as a normal Linux U-mode process (no enclave),
 * using the exact same warm-up and m5_reset_stats / m5_dump_stats window
 * as main_beebs_linux_spearv.c for 1:1 comparison.
 */

#include <stdint.h>
#include <stdio.h>

#include "support.h"

#ifndef BENCH_NAME
#define BENCH_NAME "beebs"
#endif

#ifndef BENCH_ITERS
#define BENCH_ITERS 1
#endif

static inline uint64_t get_cycles(void) {
    uint64_t cycle;
    asm volatile("rdcycle %0" : "=r"(cycle));
    return cycle;
}

static inline void m5_reset_stats(uint64_t delay, uint64_t period) {
    register uint64_t a0 asm("a0") = delay;
    register uint64_t a1 asm("a1") = period;
    asm volatile(".word 0x8000007b" : "+r"(a0) : "r"(a1) : "memory");
}

static inline void m5_dump_stats(uint64_t delay, uint64_t period) {
    register uint64_t a0 asm("a0") = delay;
    register uint64_t a1 asm("a1") = period;
    asm volatile(".word 0x8200007b" : "+r"(a0) : "r"(a1) : "memory");
}

int main(void) {
    printf("\n=======================================================\n");
    printf("  BEEBS-LINUX: %s (BASELINE U-MODE)\n", BENCH_NAME);
    printf("=======================================================\n");

    initialise_board();
    initialise_benchmark();

    /* Warm-up run */
    benchmark();
    initialise_benchmark();

    /* Isolated measurement window */
    m5_reset_stats(0, 0);
    uint64_t start_cycles = get_cycles();
    int result = 0;
    for (int _iter = 0; _iter < BENCH_ITERS; _iter++) {
        initialise_benchmark();
        result = benchmark();
    }
    uint64_t end_cycles = get_cycles();
    m5_dump_stats(0, 0);

    uint64_t total_cycles = end_cycles - start_cycles;
    int correct = verify_benchmark(result);

    printf("[BEEBS-LINUX-BASELINE] Result=%d Verification=%s Cycles=%lu\n",
           result, correct ? "PASSED" : "FAILED", (unsigned long)total_cycles);

    return (correct == 1) ? 0 : 1;
}
