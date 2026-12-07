#include <string.h>
#include "config.h"
#include "mtrap.h"
#include "bits.h"
#include "vm.h"
#include "spearv_bench_lib.h"
#include "support.h"

#define NORMAL_RODATA __attribute__((section(".rodata.normal")))
#define NORMAL_TEXT   __attribute__((section(".text.normal")))
#define NORMAL_DATA   __attribute__((section(".data.normal")))
#define NORMAL_BSS    __attribute__((section(".bss.normal")))

#ifndef BENCH_NAME
#define BENCH_NAME "beebs"
#endif

#ifndef BENCH_ITERS
#define BENCH_ITERS 1
#endif

#ifndef TRIALS
#define TRIALS 3
#endif

extern void sm_platform_init(uint64_t dram_base, uint64_t dram_size);
extern pte_t* root_page_table;
extern char _enclave_stack_top[];
extern char _normal_stack_top[];

static const char str_bench_name[]  NORMAL_RODATA = BENCH_NAME;
static const char str_mode_plain[]  NORMAL_RODATA = "[MODE] PLAIN ./beebs-";
static const char str_trial[]       NORMAL_RODATA = " trial=";
static const char str_slash[]       NORMAL_RODATA = "/";
static const char str_beebs_iters[] NORMAL_RODATA = "[BEEBS] iters=";
static const char str_start_cyc[]   NORMAL_RODATA = " start_cycles=";
static const char str_split_cyc[]   NORMAL_RODATA = " split_cycles=";
static const char str_end_cyc[]     NORMAL_RODATA = " end_cycles=";
static const char str_ft_cyc[]      NORMAL_RODATA = " first_touch_cycles=";
static const char str_ss_cyc[]      NORMAL_RODATA = " steady_cycles=";
static const char str_bench_cyc[]   NORMAL_RODATA = " bench_cycles=";
static const char str_pass[]        NORMAL_RODATA = "[PASS] ./beebs-";
static const char str_fail[]        NORMAL_RODATA = "[FAIL] ./beebs-";
static const char str_nl[]          NORMAL_RODATA = "\n";

static void NORMAL_TEXT print_beebs_line(
    uint64_t iters, uint64_t start_c, uint64_t split_c, uint64_t end_c) {
    uint64_t ft = split_c - start_c;
    uint64_t ss = (iters > 1) ? (end_c - split_c) : 0;
    uint64_t tot = end_c - start_c;
    print_str(str_beebs_iters);
    print_num(iters);
    print_str(str_start_cyc);
    print_num(start_c);
    print_str(str_split_cyc);
    print_num(split_c);
    print_str(str_end_cyc);
    print_num(end_c);
    print_str(str_ft_cyc);
    print_num(ft);
    print_str(str_ss_cyc);
    print_num(ss);
    print_str(str_bench_cyc);
    print_num(tot);
    print_str(str_nl);
}

void NORMAL_TEXT __attribute__((noinline)) baseline_exit(int all_correct) {
    if (all_correct) {
        print_str(str_pass);
    } else {
        print_str(str_fail);
    }
    print_str(str_bench_name);
    print_str(str_nl);
    m5_exit(0);
}

/* Placed at the exact start of .text (_enclave_code_start) with identical layout to run_beebs_enclave */
void __attribute__((section(".text.enclave_entry"), aligned(64), noinline)) run_beebs_baseline(void) {
    initialise_board();
    initialise_benchmark();

    /* Warm-up run to pre-warm I/D caches, TLB, and train branch predictor */
    benchmark();
    initialise_benchmark();

    int all_correct = 1;
    for (int t = 1; t <= TRIALS; t++) {
        print_str(str_mode_plain);
        print_str(str_bench_name);
        print_str(str_trial);
        print_num((uint64_t)t);
        print_str(str_slash);
        print_num((uint64_t)TRIALS);
        print_str(str_nl);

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
        print_beebs_line((uint64_t)BENCH_ITERS, start_cycles, split_cycles, end_cycles);
    }

    register uint64_t a0 asm("a0") = (uint64_t)all_correct;
    asm volatile (
        "la sp, _normal_stack_top\n"
        "jr %1\n"
        : "+r"(a0)
        : "r"(baseline_exit)
        : "memory"
    );
}

void NORMAL_TEXT u_mode_entry(void) {
    /* Adjust sp to match SPEAR-V trap_eenter stack pointer (_enclave_stack_top - 16*sizeof(uint64_t)) */
    asm volatile (
        "la sp, _enclave_stack_top\n"
        "addi sp, sp, -128\n"
        "la t0, run_beebs_baseline\n"
        "jr t0\n"
    );
}

void NORMAL_TEXT init_first_hart(uintptr_t hartid, uintptr_t dtb) {
    (void)hartid;
    (void)dtb;

    /* Initialize platform & Sv39 page tables (64MB DRAM @ 0x80000000, MTAG0) */
    sm_platform_init(0x80000000ULL, 64ULL * 1024ULL * 1024ULL);

    /* Enable Sv39 paging in SATP */
    uintptr_t satp_val = ((uintptr_t)root_page_table >> RISCV_PGSHIFT) | SATP_MODE_CHOICE;
    write_csr(satp, satp_val);
    asm volatile ("sfence.vma" ::: "memory");

    /* Drop from M-mode to U-mode (PRV_U) with mscratch set to M-mode trap stack */
    uintptr_t mstatus = read_csr(mstatus);
    mstatus = INSERT_FIELD(mstatus, MSTATUS_MPP, PRV_U);
    mstatus = INSERT_FIELD(mstatus, MSTATUS_MPIE, 0);
    mstatus |= MSTATUS_SUM;
    write_csr(mstatus, mstatus);
    write_csr(mscratch, MACHINE_STACK_TOP() - MENTRY_FRAME_SIZE);
    write_csr(mepc, u_mode_entry);

    asm volatile (
        "la sp, _normal_stack_top\n"
        "mret\n"
    );
    __builtin_unreachable();
}
