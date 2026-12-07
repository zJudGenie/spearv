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

extern void sm_platform_init(uint64_t dram_base, uint64_t dram_size);
extern pte_t* root_page_table;
extern char _enclave_stack_top[];
extern char _normal_stack_top[];

static const char str_bench_name[]  NORMAL_RODATA = BENCH_NAME;
static const char str_header1[]     NORMAL_RODATA = "\n=======================================================\n";
static const char str_header2[]     NORMAL_RODATA = "  BEEBS BENCHMARK: ";
static const char str_header3[]     NORMAL_RODATA = " (BASELINE - Sv39 Paging, MTAG0)\n";
static const char str_header4[]     NORMAL_RODATA = "  Protection: None (Standard Sv39 Virtual Memory)\n";
static const char str_header5[]     NORMAL_RODATA = "=======================================================\n";
static const char str_exit_res[]    NORMAL_RODATA = "[BEEBS-BASELINE] Benchmark Result: ";
static const char str_exit_ver[]    NORMAL_RODATA = "[BEEBS-BASELINE] Verification: ";
static const char str_exit_pass[]   NORMAL_RODATA = "PASSED (Result Validated)\n";
static const char str_exit_fail[]   NORMAL_RODATA = "FAILED / UNVERIFIED\n";
static const char str_exit_cyc[]    NORMAL_RODATA = "[BEEBS-BASELINE] Total CPU Cycles: ";
static const char str_nl[]          NORMAL_RODATA = "\n";
static const char str_footer[]      NORMAL_RODATA = "=======================================================\n\n";

void NORMAL_TEXT __attribute__((noinline)) baseline_exit(int result, int correct, uint64_t total_cycles) {
    print_str(str_exit_res);
    print_num((uint64_t)result);
    print_str(str_nl);
    print_str(str_exit_ver);
    if (correct == 1) {
        print_str(str_exit_pass);
    } else {
        print_str(str_exit_fail);
    }

    print_str(str_exit_cyc);
    print_num(total_cycles);
    print_str(str_nl);
    print_str(str_footer);

    m5_exit(0);
}

/* Placed at the exact start of .text (_enclave_code_start) with identical layout to run_beebs_enclave */
void __attribute__((section(".text.enclave_entry"), aligned(64), noinline)) run_beebs_baseline(void) {
    initialise_board();
    initialise_benchmark();

    /* Warm-up run to pre-warm I/D caches, TLB, and train branch predictor */
    benchmark();
    initialise_benchmark();

    /* Isolated measurement window for benchmark() loop */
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

    register uint64_t a0 asm("a0") = (uint64_t)result;
    register uint64_t a1 asm("a1") = (uint64_t)correct;
    register uint64_t a2 asm("a2") = total_cycles;
    asm volatile (
        "la sp, _normal_stack_top\n"
        "jr %3\n"
        : "+r"(a0), "+r"(a1), "+r"(a2)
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

    print_str(str_header1);
    print_str(str_header2);
    print_str(str_bench_name);
    print_str(str_header3);
    print_str(str_header4);
    print_str(str_header5);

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
