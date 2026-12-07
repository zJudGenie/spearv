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

/* Lifecycle cycle measurements saved in normal host data */
static volatile uint64_t NORMAL_DATA cyc_tagreset = 0;
static volatile uint64_t NORMAL_DATA cyc_ecreate  = 0;
static volatile uint64_t NORMAL_DATA cyc_eenter   = 0;
static volatile uint64_t NORMAL_DATA cyc_eexit    = 0;
static volatile uint64_t NORMAL_DATA cyc_edestroy = 0;

/* Enclave benchmark results saved in enclave data and passed back via EEXIT */
static volatile uint64_t g_enclave_bench_cycles = 0;
static volatile int g_enclave_result = 0;
static volatile int g_enclave_correct = 0;

static ecreate_args_t NORMAL_DATA g_ecreate_args __attribute__((aligned(64)));

static const char str_bench_name[]  NORMAL_RODATA = BENCH_NAME;
static const char str_header1[]     NORMAL_RODATA = "\n=======================================================\n";
static const char str_header2[]     NORMAL_RODATA = "  BEEBS BENCHMARK: ";
static const char str_header3[]     NORMAL_RODATA = " (SPEAR-V TEE ENCLAVE)\n";
static const char str_header4[]     NORMAL_RODATA = "  Protection: SPEAR-V Security Monitor + Page-Granular Memory Tagging\n";
static const char str_header5[]     NORMAL_RODATA = "=======================================================\n";

static const char str_u_tagreset[]  NORMAL_RODATA = "  [Host U-Mode] Calling api_tagreset2() to initialize Tag Store...\n";
static const char str_u_ecreate[]   NORMAL_RODATA = "  [Host U-Mode] Calling api_ecreate2() (with do_ppage=1 for immutable PTs)...\n";
static const char str_u_eenter[]    NORMAL_RODATA = "  [Host U-Mode] Calling api_eenter() -> Entering SPEAR-V Enclave...\n";
static const char str_u_eexit[]     NORMAL_RODATA = "  [Host U-Mode] Returned from Enclave via api_eexit()!\n";
static const char str_u_edestroy[]  NORMAL_RODATA = "  [Host U-Mode] Calling api_edestroy() to wipe and release enclave pages...\n";

static const char str_lc_header[]   NORMAL_RODATA = "\n[SPEAR-V Enclave Lifecycle Breakdown]:\n";
static const char str_lc_tagreset[] NORMAL_RODATA = "  - api_tagreset2 (Tag Store Init): ";
static const char str_lc_ecreate[]  NORMAL_RODATA = "  - api_ecreate2  (Enclave Setup):  ";
static const char str_lc_edestroy[] NORMAL_RODATA = "  - api_edestroy  (Enclave Wipe):   ";
static const char str_cycles[]      NORMAL_RODATA = " cycles\n";

static const char str_exit_res[]    NORMAL_RODATA = "[BEEBS-SPEARV] Benchmark Result: ";
static const char str_exit_ver[]    NORMAL_RODATA = "[BEEBS-SPEARV] Verification: ";
static const char str_exit_pass[]   NORMAL_RODATA = "PASSED (Result Validated, SPEAR-V Enclave Verified)\n";
static const char str_exit_fail[]   NORMAL_RODATA = "FAILED / UNVERIFIED\n";
static const char str_exit_cyc[]    NORMAL_RODATA = "[BEEBS-SPEARV] Total CPU Cycles: ";
static const char str_nl[]          NORMAL_RODATA = "\n";
static const char str_footer[]      NORMAL_RODATA = "=======================================================\n\n";

/*
 * Enclave entry point placed at the start of .text (_enclave_code_start).
 * Executed in U-mode with CSR_U_MEID = e_id, CSR_U_EAM = EAM_ENCLAVE,
 * and CSR_U_TAG_CONTROL |= TAG_CTRL_NC_PTW_IN_E.
 */
void __attribute__((section(".text.enclave_entry"), aligned(64), noinline)) run_beebs_enclave(void) {
    initialise_board();
    initialise_benchmark();

    /* Warm-up run inside the enclave to pre-warm I/D caches, TLB (with tag bits), and BP */
    benchmark();
    initialise_benchmark();

    /* Isolated measurement window for benchmark() loop inside the SPEAR-V enclave */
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

    /* 1. Initialize SPEAR-V Tag Store in MTAG64 (or configured mode) */
    print_str(str_u_tagreset);
    t0 = get_cycles();
    uint64_t active_mode = api_tagreset2(SPEARV_TAG_MODE, SPEARV_TAG_CTRL_FLAGS);
    t1 = get_cycles();
    cyc_tagreset = t1 - t0;
    (void)active_mode;

    /* 2. Create SPEAR-V Enclave covering code/rodata/data/bss and enclave stack */
    print_str(str_u_ecreate);
    g_ecreate_args.desired_time = 0;
    g_ecreate_args.enclave_code_entry = 0;
    g_ecreate_args.do_ppage = 1; /* Also lock & tag intermediate Sv39 Page Tables as PT_PAGETABLE + immutable */

    uintptr_t statuspage = (uintptr_t)_statuspage_va;
    uintptr_t stack_base = (uintptr_t)_enclave_stack_bottom;
    uint64_t  stack_size = (uintptr_t)_enclave_stack_top - (uintptr_t)_enclave_stack_bottom;
    uintptr_t code_base  = (uintptr_t)_enclave_code_start;
    uint64_t  code_size  = (uintptr_t)_enclave_code_end - (uintptr_t)_enclave_code_start;

    t0 = get_cycles();
    uint64_t rc_create = api_ecreate2(statuspage, stack_base, stack_size, code_base, code_size, &g_ecreate_args);
    t1 = get_cycles();
    cyc_ecreate = t1 - t0;
    (void)rc_create;

    /* 3. Enter Enclave and execute BEEBS benchmark */
    print_str(str_u_eenter);
    uint64_t packed_ret = ourthing_2(EENTER, statuspage);
    print_str(str_u_eexit);

    int correct = (int)((packed_ret >> 63) & 1);
    int result  = (int)((packed_ret >> 48) & 0x7fff);
    uint64_t total_cycles = packed_ret & 0xffffffffffffULL;

    /* 4. Destroy Enclave */
    print_str(str_u_edestroy);
    t0 = get_cycles();
    api_edestroy(statuspage);
    t1 = get_cycles();
    cyc_edestroy = t1 - t0;

    /* 5. Print Lifecycle and Benchmark Summary */
    print_str(str_lc_header);
    print_str(str_lc_tagreset);
    print_num(cyc_tagreset);
    print_str(str_cycles);
    print_str(str_lc_ecreate);
    print_num(cyc_ecreate);
    print_str(str_cycles);
    print_str(str_lc_edestroy);
    print_num(cyc_edestroy);
    print_str(str_cycles);
    print_str(str_nl);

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
