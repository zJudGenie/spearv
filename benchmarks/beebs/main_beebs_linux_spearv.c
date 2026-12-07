/*
 * SPEAR-V Linux Userspace Host + Enclave Runner for BEEBS Benchmarks
 *
 * Runs each BEEBS benchmark inside a SPEAR-V enclave on Linux, measuring
 * cycles with rdcycle and isolating gem5 stats with m5_reset_stats / m5_dump_stats.
 */

#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "support.h"

#define PAGESIZE 4096

#ifndef BENCH_NAME
#define BENCH_NAME "beebs"
#endif

#ifndef BENCH_ITERS
#define BENCH_ITERS 1
#endif

#ifndef SPEARV_TAG_MODE
#define SPEARV_TAG_MODE 2 /* MTAG64 */
#endif

#ifndef SPEARV_TAG_CTRL_FLAGS
#define SPEARV_TAG_CTRL_FLAGS 0x10ULL /* all hardware checks active */
#endif

/* SPEAR-V SM API numbers (spearv/riscv-pk/machine/tag_api.h) */
#define ECREATE   3
#define EENTER    4
#define EEXIT     5
#define EDESTROY  6
#define TAGRESET 10

/* Must match spearv/riscv-pk/machine/tag_api.h exactly */
typedef struct {
    uint64_t desired_time;
    uint64_t enclave_code_entry;
    uint64_t out_irq_cnt;
    uint64_t out_irq_delegation_ticks;
    uint64_t out_irq_return_ticks;
    uint64_t do_ppage;
    uint64_t unused[15];
} ecreate_args_t;

extern char __enclave_start[];
extern char __enclave_text_end[];
extern char __enclave_data_start[];
extern char __enclave_end[];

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

static inline uint64_t sm_call2(uint64_t id, uint64_t arg1) {
    register uint64_t a0 asm("a0") = id;
    register uint64_t a1 asm("a1") = arg1;
    asm volatile(".word 0x7b"
                 : "+r"(a0), "+r"(a1)
                 :
                 : "a2", "a3", "a4", "a5", "a6", "a7",
                   "t0", "t1", "t2", "t3", "t4", "t5", "t6",
                   "memory");
    return a0;
}

static inline uint64_t sm_call3(uint64_t id, uint64_t arg1, uint64_t arg2) {
    register uint64_t a0 asm("a0") = id;
    register uint64_t a1 asm("a1") = arg1;
    register uint64_t a2 asm("a2") = arg2;
    asm volatile(".word 0x7b" : "+r"(a0) : "r"(a1), "r"(a2) : "memory");
    return a0;
}

static inline uint64_t sm_call7(
    uint64_t id, uint64_t arg1, uint64_t arg2, uint64_t arg3,
    uint64_t arg4, uint64_t arg5, uint64_t arg6
) {
    register uint64_t a0 asm("a0") = id;
    register uint64_t a1 asm("a1") = arg1;
    register uint64_t a2 asm("a2") = arg2;
    register uint64_t a3 asm("a3") = arg3;
    register uint64_t a4 asm("a4") = arg4;
    register uint64_t a5 asm("a5") = arg5;
    register uint64_t a6 asm("a6") = arg6;
    asm volatile(".word 0x7b"
                 : "+r"(a0)
                 : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a6)
                 : "memory");
    return a0;
}

/*
 * Enclave entry point placed at __enclave_start (.text.enclave_entry).
 * Calls only functions inside support_linux.o and <bench>_linux_bench.o.
 */
static volatile int g_trial_idx __attribute__((section(".data.enclave"))) = 0;

void __attribute__((section(".text.enclave_entry"), aligned(64), noinline))
run_beebs_enclave(void) {
    initialise_board();
    initialise_benchmark();

    if (g_trial_idx == 0) {
        /* Warm-up run inside enclave */
        benchmark();
        initialise_benchmark();

        register uint64_t a0 asm("a0") = EEXIT;
        register uint64_t a1 asm("a1") = (1ULL << 63);
        asm volatile(".word 0x7b" : "+r"(a0) : "r"(a1) : "memory");
        __builtin_unreachable();
    }

    if (g_trial_idx == 1) {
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
    if (g_trial_idx == 1) {
        m5_dump_stats(0, 0);
    }

    uint64_t first_touch = split_cycles - start_cycles;
    uint64_t steady = (BENCH_ITERS > 1) ? (end_cycles - split_cycles) : 0;
    int correct = verify_benchmark(result);

    /* Pack (correct[63], start_lo[62:47], first_touch[46:24], steady[23:0]) */
    uint64_t packed_ret = ((uint64_t)(correct & 1) << 63) |
                          ((start_cycles & 0xFFFFULL) << 47) |
                          ((first_touch & 0x7FFFFFULL) << 24) |
                          (steady & 0xFFFFFFULL);

    register uint64_t a0 asm("a0") = EEXIT;
    register uint64_t a1 asm("a1") = packed_ret;
    asm volatile(".word 0x7b" : "+r"(a0) : "r"(a1) : "memory");
    __builtin_unreachable();
}

static int get_trials(void) {
    const char *env = getenv("TRIALS");
    if (!env || !*env) {
        return 3;
    }
    int t = atoi(env);
    return (t > 0) ? t : 3;
}

static void *alloc_pinned_pages(size_t size, int prot) {
    void *p = mmap(NULL, size, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        perror("mmap");
        return NULL;
    }
    madvise(p, size, MADV_NOHUGEPAGE);
    memset(p, 0, size);
    if (mlock(p, size) != 0) {
        perror("mlock");
    }
    return p;
}

static int run_enclave_trial(int trial_idx) {
    uintptr_t code_base = (uintptr_t)__enclave_start;
    size_t text_size = (uintptr_t)__enclave_text_end - (uintptr_t)__enclave_start;
    uintptr_t data_base = (uintptr_t)__enclave_data_start;
    size_t data_size = (uintptr_t)__enclave_end - (uintptr_t)__enclave_data_start;
    size_t code_size = (uintptr_t)__enclave_end - (uintptr_t)__enclave_start;
    size_t stack_size = 8 * PAGESIZE;

    g_trial_idx = trial_idx;

    /* Enforce strict W^X on enclave pages, non-THP, resident and locked */
    madvise((void *)code_base, code_size, MADV_NOHUGEPAGE);
    if (text_size > 0 &&
        mprotect((void *)code_base, text_size, PROT_READ | PROT_EXEC) != 0) {
        perror("mprotect RX");
        return 0;
    }
    if (data_size > 0 &&
        mprotect((void *)data_base, data_size, PROT_READ | PROT_WRITE) != 0) {
        perror("mprotect RW");
        return 0;
    }
    if (mlock((void *)code_base, code_size) != 0) {
        perror("mlock enclave");
        return 0;
    }
    __builtin___clear_cache((char *)code_base, (char *)code_base + text_size);

    void *statuspage = alloc_pinned_pages(PAGESIZE, PROT_READ | PROT_WRITE);
    void *stack_mem  = alloc_pinned_pages(stack_size, PROT_READ | PROT_WRITE);
    if (!statuspage || !stack_mem) {
        return 0;
    }

    /* Flush stdio BEFORE ECREATE so no syscall/page-table write occurs while do_ppage=1 */
    fflush(stdout);

    ecreate_args_t args;
    memset(&args, 0, sizeof(args));
    args.desired_time = 0;
    args.do_ppage = 1;

    uint64_t create_start = get_cycles();
    uint64_t rc_create = sm_call7(
        ECREATE,
        (uint64_t)statuspage,
        (uint64_t)stack_mem,
        stack_size,
        (uint64_t)code_base,
        code_size,
        (uint64_t)&args
    );
    uint64_t create_end = get_cycles();
    if (rc_create != 0) {
        fprintf(stderr, "FAIL: ECREATE returned %lu\n", (unsigned long)rc_create);
        return 0;
    }

    uint64_t run_start = get_cycles();
    uint64_t packed_ret = sm_call2(EENTER, (uint64_t)statuspage);

    uint64_t teardown_start = get_cycles();
    uint64_t rc_destroy = sm_call2(EDESTROY, (uint64_t)statuspage);
    uint64_t teardown_end = get_cycles();

    munlock((void *)code_base, code_size);
    munlock(statuspage, PAGESIZE);
    munlock(stack_mem, stack_size);
    munmap(statuspage, PAGESIZE);
    munmap(stack_mem, stack_size);

    int correct = (int)((packed_ret >> 63) & 1);
    if (trial_idx > 0) {
        uint64_t start_lo    = (packed_ret >> 47) & 0xFFFFULL;
        uint64_t first_touch = (packed_ret >> 24) & 0x7FFFFFULL;
        uint64_t steady      = packed_ret & 0xFFFFFFULL;

        uint64_t boot_cycles  = (start_lo - (run_start & 0xFFFFULL)) & 0xFFFFULL;
        uint64_t start_cycles = run_start + boot_cycles;
        uint64_t split_cycles = start_cycles + first_touch;
        uint64_t end_cycles   = split_cycles + steady;
        uint64_t total_cycles = first_touch + steady;

        printf("[BEEBS] iters=%d start_cycles=%lu split_cycles=%lu end_cycles=%lu "
               "first_touch_cycles=%lu steady_cycles=%lu bench_cycles=%lu\n",
               BENCH_ITERS,
               (unsigned long)start_cycles,
               (unsigned long)split_cycles,
               (unsigned long)end_cycles,
               (unsigned long)first_touch,
               (unsigned long)steady,
               (unsigned long)total_cycles);
        printf("[SPEARV] ./beebs-%s create_cycles=%lu run_start_cycles=%lu teardown_cycles=%lu\n",
               BENCH_NAME,
               (unsigned long)(create_end - create_start),
               (unsigned long)run_start,
               (unsigned long)(teardown_end - teardown_start));
        fflush(stdout);
    }

    return (correct == 1 && rc_destroy == 0);
}

static int run_enclave_in_child(int trial_idx) {
    fflush(stdout);
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return 0;
    }
    if (pid == 0) {
        int ok = run_enclave_trial(trial_idx);
        _exit(ok ? 0 : 1);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        return 0;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int main(void) {
    int trials = get_trials();

    /* Warm-up enclave lifecycle */
    if (!run_enclave_in_child(0)) {
        fprintf(stderr, "[FAIL] ./beebs-%s: enclave warm-up failed\n", BENCH_NAME);
        return 1;
    }

    for (int t = 1; t <= trials; t++) {
        printf("[MODE] EAPP ./beebs-%s trial=%d/%d\n", BENCH_NAME, t, trials);
        fflush(stdout);
        if (!run_enclave_in_child(t)) {
            fprintf(stderr, "[FAIL] ./beebs-%s: enclave trial %d/%d failed\n", BENCH_NAME, t, trials);
            return 1;
        }
    }

    printf("[PASS] ./beebs-%s\n", BENCH_NAME);
    fflush(stdout);
    return 0;
}
