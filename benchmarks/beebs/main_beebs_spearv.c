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

#ifndef SPEARV_TAG_MODE
#define SPEARV_TAG_MODE MTAG64
#endif

/* Full SPEAR-V security checks enabled:
 *   bit 0 (DISABLE_TAG_COMPARE_CHECKS) = 0 -> VPN, PTE perms, EID, EAM checks ACTIVE
 *   bit 1 (DISABLE_IMM_PT_CHECKS)      = 0 -> Page table immutability checks ACTIVE
 *   bit 3 (DISABLE_IMM_WRITE_CHECK)    = 0 -> Immutable page write protection ACTIVE
 * Note: tag_init() in tag_tagstore.c treats tag_ctrl_flags == 0 as "use defaults",
 * so we pass 0x10 (stripped by & 0xF to 0x0 in tag_init) to enable ALL hardware checks!
 */
#ifndef SPEARV_TAG_CTRL_FLAGS
#define SPEARV_TAG_CTRL_FLAGS 0x10ULL
#endif

extern void sm_platform_init(uint64_t dram_base, uint64_t dram_size);
extern pte_t* root_page_table;
extern char _statuspage_va[];
extern char _enclave_code_start[];
extern char _enclave_code_end[];
extern char _enclave_stack_bottom[];
extern char _enclave_stack_top[];
extern char _normal_stack_top[];

/* Backup buffer in normal memory to restore enclave pages wiped by api_edestroy() */
static uint8_t NORMAL_BSS enclave_backup[256 * 1024] __attribute__((aligned(4096)));

/* Trial index written by host before api_ecreate2() (0 = warm-up, 1..TRIALS = measured) */
static volatile int g_trial_idx = 0;

static ecreate_args_t NORMAL_DATA g_ecreate_args __attribute__((aligned(64)));

/* Enclave rodata strings (in .enclave.text/.rodata) */
static const char enc_beebs_iters[] = "[BEEBS] iters=";
static const char enc_start_cyc[]   = " start_cycles=";
static const char enc_split_cyc[]   = " split_cycles=";
static const char enc_end_cyc[]     = " end_cycles=";
static const char enc_ft_cyc[]      = " first_touch_cycles=";
static const char enc_ss_cyc[]      = " steady_cycles=";
static const char enc_bench_cyc[]   = " bench_cycles=";
static const char enc_nl[]          = "\n";

/* Host normal rodata strings */
static const char str_bench_name[]  NORMAL_RODATA = BENCH_NAME;
static const char str_mode_eapp[]   NORMAL_RODATA = "[MODE] EAPP ./beebs-";
static const char str_trial[]       NORMAL_RODATA = " trial=";
static const char str_slash[]       NORMAL_RODATA = "/";
static const char str_spearv_lc[]   NORMAL_RODATA = "[SPEARV] ./beebs-";
static const char str_create_cyc[]  NORMAL_RODATA = " create_cycles=";
static const char str_run_start[]   NORMAL_RODATA = " run_start_cycles=";
static const char str_td_cyc[]      NORMAL_RODATA = " teardown_cycles=";
static const char str_tr_cyc[]      NORMAL_RODATA = " tagreset_cycles=";
static const char str_pass[]        NORMAL_RODATA = "[PASS] ./beebs-";
static const char str_fail[]        NORMAL_RODATA = "[FAIL] ./beebs-";
static const char str_nl[]          NORMAL_RODATA = "\n";

static void print_beebs_enclave_line(
    uint64_t iters, uint64_t start_c, uint64_t split_c, uint64_t end_c) {
    uint64_t ft = split_c - start_c;
    uint64_t ss = (iters > 1) ? (end_c - split_c) : 0;
    uint64_t tot = end_c - start_c;
    print_str(enc_beebs_iters);
    print_num(iters);
    print_str(enc_start_cyc);
    print_num(start_c);
    print_str(enc_split_cyc);
    print_num(split_c);
    print_str(enc_end_cyc);
    print_num(end_c);
    print_str(enc_ft_cyc);
    print_num(ft);
    print_str(enc_ss_cyc);
    print_num(ss);
    print_str(enc_bench_cyc);
    print_num(tot);
    print_str(enc_nl);
}

/*
 * Enclave entry point placed at the start of .text (_enclave_code_start).
 * Executed in U-mode with CSR_U_MEID = e_id, CSR_U_EAM = EAM_ENCLAVE,
 * and CSR_U_TAG_CONTROL |= TAG_CTRL_NC_PTW_IN_E.
 */
void __attribute__((section(".text.enclave_entry"), aligned(64), noinline)) run_beebs_enclave(void) {
    initialise_board();
    initialise_benchmark();

    if (g_trial_idx == 0) {
        /* Warm-up run inside the enclave */
        benchmark();
        initialise_benchmark();
        ourthing_2(EEXIT, 1ULL << 63);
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

    uint64_t total_cycles = end_cycles - start_cycles;
    int correct = verify_benchmark(result);

    print_beebs_enclave_line((uint64_t)BENCH_ITERS, start_cycles, split_cycles, end_cycles);

    /* Pack (correct, result, total_cycles) into a 64-bit return value passed via EEXIT (a1 -> host a0):
     *   bit [63]    : correct (1 bit)
     *   bits [62:48]: result & 0x7fff (15 bits)
     *   bits [47:0] : total_cycles (48 bits)
     */
    uint64_t packed_ret = ((uint64_t)(correct & 1) << 63) |
                          ((uint64_t)(result & 0x7fff) << 48) |
                          (total_cycles & 0xffffffffffffULL);

    ourthing_2(EEXIT, packed_ret);
    __builtin_unreachable();
}

void NORMAL_TEXT host_u_mode_lifecycle(void) {
    uint64_t t0, t1;

    uintptr_t statuspage = (uintptr_t)_statuspage_va;
    uintptr_t stack_base = (uintptr_t)_enclave_stack_bottom;
    uint64_t  stack_size = (uintptr_t)_enclave_stack_top - (uintptr_t)_enclave_stack_bottom;
    uintptr_t code_base  = (uintptr_t)_enclave_code_start;
    uint64_t  code_size  = (uintptr_t)_enclave_code_end - (uintptr_t)_enclave_code_start;

    if (code_size > sizeof(enclave_backup)) {
        print_str(str_fail);
        print_str(str_bench_name);
        print_str(str_nl);
        m5_exit(0);
    }

    /* Snapshot pristine enclave image before api_edestroy() wipes it */
    for (uint64_t i = 0; i < code_size; i++) {
        enclave_backup[i] = ((volatile uint8_t *)code_base)[i];
    }

    /* 1. Initialize SPEAR-V Tag Store in MTAG64 (or configured mode) */
    t0 = get_cycles();
    uint64_t active_mode = api_tagreset2(SPEARV_TAG_MODE, SPEARV_TAG_CTRL_FLAGS);
    t1 = get_cycles();
    uint64_t cyc_tagreset = t1 - t0;
    (void)active_mode;

    int all_correct = 1;
    for (int t = 0; t <= TRIALS; t++) {
        if (t > 0) {
            /* Restore enclave code/rodata/data/bss wiped by previous api_edestroy() */
            for (uint64_t i = 0; i < code_size; i++) {
                ((volatile uint8_t *)code_base)[i] = enclave_backup[i];
            }
            asm volatile("fence.i" ::: "memory");

            print_str(str_mode_eapp);
            print_str(str_bench_name);
            print_str(str_trial);
            print_num((uint64_t)t);
            print_str(str_slash);
            print_num((uint64_t)TRIALS);
            print_str(str_nl);
        }

        g_trial_idx = t;

        g_ecreate_args.desired_time = 0;
        g_ecreate_args.enclave_code_entry = 0;
        g_ecreate_args.do_ppage = 1; /* Lock & tag intermediate Sv39 PTs as PT_PAGETABLE + immutable */

        t0 = get_cycles();
        uint64_t rc_create = api_ecreate2(statuspage, stack_base, stack_size, code_base, code_size, &g_ecreate_args);
        t1 = get_cycles();
        uint64_t cyc_ecreate = t1 - t0;
        (void)rc_create;

        uint64_t run_start = get_cycles();
        uint64_t packed_ret = ourthing_2(EENTER, statuspage);
        int correct = (int)((packed_ret >> 63) & 1);
        if (correct != 1) {
            all_correct = 0;
        }

        t0 = get_cycles();
        api_edestroy(statuspage);
        t1 = get_cycles();
        uint64_t cyc_edestroy = t1 - t0;

        if (t > 0) {
            print_str(str_spearv_lc);
            print_str(str_bench_name);
            print_str(str_create_cyc);
            print_num(cyc_ecreate);
            print_str(str_run_start);
            print_num(run_start);
            print_str(str_td_cyc);
            print_num(cyc_edestroy);
            print_str(str_tr_cyc);
            print_num(cyc_tagreset);
            print_str(str_nl);
        }
    }

    if (all_correct) {
        print_str(str_pass);
    } else {
        print_str(str_fail);
    }
    print_str(str_bench_name);
    print_str(str_nl);

    m5_exit(0);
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

    /* Drop from M-mode to Host U-mode (PRV_U) with mscratch set to M-mode trap stack */
    uintptr_t mstatus = read_csr(mstatus);
    mstatus = INSERT_FIELD(mstatus, MSTATUS_MPP, PRV_U);
    mstatus = INSERT_FIELD(mstatus, MSTATUS_MPIE, 0);
    mstatus |= MSTATUS_SUM;
    write_csr(mstatus, mstatus);
    write_csr(mscratch, MACHINE_STACK_TOP() - MENTRY_FRAME_SIZE);
    write_csr(mepc, host_u_mode_lifecycle);

    asm volatile (
        "la sp, _normal_stack_top\n"
        "mret\n"
    );
    __builtin_unreachable();
}
