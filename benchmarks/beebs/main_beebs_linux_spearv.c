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
void __attribute__((section(".text.enclave_entry"), aligned(64), noinline))
run_beebs_enclave(void) {
    initialise_board();
    initialise_benchmark();

    /* Warm-up run inside enclave */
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

    uint64_t packed_ret = ((uint64_t)(correct & 1) << 63) |
                          ((uint64_t)(result & 0x7fff) << 48) |
                          (total_cycles & 0xffffffffffffULL);

    register uint64_t a0 asm("a0") = EEXIT;
    register uint64_t a1 asm("a1") = packed_ret;
    asm volatile(".word 0x7b" : "+r"(a0) : "r"(a1) : "memory");
    __builtin_unreachable();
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

int main(void) {
    uintptr_t code_base = (uintptr_t)__enclave_start;
    size_t text_size = (uintptr_t)__enclave_text_end - (uintptr_t)__enclave_start;
    uintptr_t data_base = (uintptr_t)__enclave_data_start;
    size_t data_size = (uintptr_t)__enclave_end - (uintptr_t)__enclave_data_start;
    size_t code_size = (uintptr_t)__enclave_end - (uintptr_t)__enclave_start;
    size_t stack_size = 8 * PAGESIZE;

    printf("\n=======================================================\n");
    printf("  BEEBS-LINUX: %s (SPEAR-V ENCLAVE, mode=%d, do_ppage=1, W^X)\n",
           BENCH_NAME, SPEARV_TAG_MODE);
    printf("  Enclave RX: %p - %p (%zu bytes) | RW: %p - %p (%zu bytes)\n",
           (void *)code_base, (void *)__enclave_text_end, text_size,
           (void *)data_base, (void *)__enclave_end, data_size);
    printf("=======================================================\n");

    /* Enforce strict W^X on enclave pages, non-THP, resident and locked */
    madvise((void *)code_base, code_size, MADV_NOHUGEPAGE);
    if (text_size > 0 &&
        mprotect((void *)code_base, text_size, PROT_READ | PROT_EXEC) != 0) {
        perror("mprotect RX");
        return 1;
    }
    if (data_size > 0 &&
        mprotect((void *)data_base, data_size, PROT_READ | PROT_WRITE) != 0) {
        perror("mprotect RW");
        return 1;
    }
    if (mlock((void *)code_base, code_size) != 0) {
        perror("mlock enclave");
        return 1;
    }
    __builtin___clear_cache((char *)code_base, (char *)code_base + text_size);

    void *statuspage = alloc_pinned_pages(PAGESIZE, PROT_READ | PROT_WRITE);
    void *stack_mem  = alloc_pinned_pages(stack_size, PROT_READ | PROT_WRITE);
    if (!statuspage || !stack_mem) {
        return 1;
    }

    /* Flush stdio BEFORE ECREATE so no syscall/page-table write occurs while do_ppage=1 */
    fflush(stdout);

    ecreate_args_t args;
    memset(&args, 0, sizeof(args));
    args.desired_time = 0;
    args.do_ppage = 1;

    uint64_t t0 = get_cycles();
    uint64_t rc_create = sm_call7(
        ECREATE,
        (uint64_t)statuspage,
        (uint64_t)stack_mem,
        stack_size,
        (uint64_t)code_base,
        code_size,
        (uint64_t)&args
    );
    uint64_t cyc_ecreate = get_cycles() - t0;
    if (rc_create != 0) {
        fprintf(stderr, "FAIL: ECREATE returned %lu\n", (unsigned long)rc_create);
        return 1;
    }

    uint64_t packed_ret = sm_call2(EENTER, (uint64_t)statuspage);

    int correct = (int)((packed_ret >> 63) & 1);
    int result  = (int)((packed_ret >> 48) & 0x7fff);
    uint64_t total_cycles = packed_ret & 0xffffffffffffULL;

    t0 = get_cycles();
    uint64_t rc_destroy = sm_call2(EDESTROY, (uint64_t)statuspage);
    uint64_t cyc_edestroy = get_cycles() - t0;

    munlock((void *)code_base, code_size);
    munlock(statuspage, PAGESIZE);
    munlock(stack_mem, stack_size);
    munmap(statuspage, PAGESIZE);
    munmap(stack_mem, stack_size);

    printf("[Lifecycle] ECREATE=%lu cyc | EDESTROY=%lu cyc\n",
           (unsigned long)cyc_ecreate,
           (unsigned long)cyc_edestroy);
    printf("[BEEBS-LINUX-SPEARV] Result=%d Verification=%s Cycles=%lu\n",
           result, correct ? "PASSED" : "FAILED", (unsigned long)total_cycles);

    return (correct == 1 && rc_destroy == 0) ? 0 : 1;
}
