/*
 * Baseline Linux Userspace Runner for BEEBS Benchmarks
 *
 * Runs each BEEBS benchmark as a normal Linux U-mode process (no enclave),
 * using the exact same warm-up and m5_reset_stats / m5_dump_stats window
 * as main_beebs_linux_spearv.c for 1:1 comparison.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "support.h"

#ifndef BENCH_NAME
#define BENCH_NAME "beebs"
#endif

#ifndef BENCH_ITERS
#define BENCH_ITERS 1
#endif

static int get_trials(void) {
    const char *env = getenv("TRIALS");
    if (!env || !*env) {
        return 3;
    }
    int t = atoi(env);
    return (t > 0) ? t : 3;
}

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
    int trials = get_trials();

    initialise_board();
    initialise_benchmark();

    /* Warm-up run */
    benchmark();
    initialise_benchmark();

    int all_correct = 1;
    for (int t = 1; t <= trials; t++) {
        printf("[MODE] PLAIN ./beebs-%s trial=%d/%d\n", BENCH_NAME, t, trials);
        fflush(stdout);

        if (t == 1) {
            m5_reset_stats(0, 0);
        }
        uint64_t start_cycles = get_cycles();
        int result = 0;
        if (BENCH_ITERS > 0) {
            initialise_benchmark();
            result = benchmark();
        }
        uint64_t split_cycles = get_cycles();

        for (int _iter = 1; _iter < BENCH_ITERS; _iter++) {
            initialise_benchmark();
            result = benchmark();
        }
        uint64_t end_cycles = get_cycles();
        if (t == 1) {
            m5_dump_stats(0, 0);
        }

        int correct = verify_benchmark(result);
        if (correct != 1) {
            all_correct = 0;
        }
        uint64_t first_touch = split_cycles - start_cycles;
        uint64_t steady = (BENCH_ITERS > 1) ? (end_cycles - split_cycles) : 0;
        uint64_t total_cycles = end_cycles - start_cycles;

        printf("[BEEBS] iters=%d start_cycles=%lu split_cycles=%lu end_cycles=%lu "
               "first_touch_cycles=%lu steady_cycles=%lu bench_cycles=%lu\n",
               BENCH_ITERS,
               (unsigned long)start_cycles,
               (unsigned long)split_cycles,
               (unsigned long)end_cycles,
               (unsigned long)first_touch,
               (unsigned long)steady,
               (unsigned long)total_cycles);
        fflush(stdout);
    }

    return all_correct ? 0 : 1;
}
