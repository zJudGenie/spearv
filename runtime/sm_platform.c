#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <string.h>
#include "config.h"
#include "mtrap.h"
#include "vm.h"
#include "tag.h"
#include "spearv_bench_lib.h"

/* Global variables required by SPEAR-V Security Monitor (machine/tag*.c, mtrap.c) */
pte_t* root_page_table = NULL;
uintptr_t mem_size_final = 0;
uintptr_t mem_size = 0;
uintptr_t mem_base = 0;
static uint64_t dummy_mtime = 0;
static uint64_t dummy_timecmp = -1ULL;
static uint32_t dummy_ipi = 0;
volatile uint64_t* mtime = &dummy_mtime;
volatile uint32_t* plic_priorities = NULL;
size_t plic_ndevs = 0;
void* kernel_start = NULL;
void* kernel_end = NULL;
long disabled_hart_mask = 0;
uint64_t hart_mask = 1;

volatile uintptr_t uart = 0;
volatile uint8_t* uart16550 = NULL;
volatile unsigned int* uart_litex = NULL;
volatile uint32_t* finisher = NULL;
uintptr_t htif = 0;

void uart_putchar(uint8_t ch) { print_char((char)ch); }
int uart_getchar(void) { return -1; }
void uart16550_putchar(uint8_t ch) { print_char((char)ch); }
int uart16550_getchar(void) { return -1; }
void uart_litex_putchar(uint8_t ch) { print_char((char)ch); }
int uart_litex_getchar(void) { return -1; }
void htif_console_putchar(uint8_t ch) { print_char((char)ch); }
int htif_console_getchar(void) { return -1; }
void htif_poweroff(void) { m5_exit(0); }

void finisher_exit(uint16_t code) {
    (void)code;
    m5_exit(0);
}

/* Override putstring in mtrap.c via Console Hook */
static void sm_init_hls(void) {
    hls_t* hls = HLS();
    memset(hls, 0, sizeof(*hls));
    hls->ipi = &dummy_ipi;
    hls->timecmp = &dummy_timecmp;
}

/* Set up 3-level Sv39 identity page tables (4KiB leaves) for [0x80000000, 0x84000000) */
#define SV39_L2_PAGES 1
#define SV39_L1_PAGES 1
#define SV39_L0_PAGES 32  /* 32 * 2MiB = 64MiB mapped as 4KiB pages */

static pte_t pt_l2[512] __attribute__((aligned(4096), section(".bss.normal")));
static pte_t pt_l1[512] __attribute__((aligned(4096), section(".bss.normal")));
static pte_t pt_l0[SV39_L0_PAGES][512] __attribute__((aligned(4096), section(".bss.normal")));

extern char _enclave_code_start[];
extern char _enclave_data_end[];

void setup_sv39_page_tables(void) {
    memset(pt_l2, 0, sizeof(pt_l2));
    memset(pt_l1, 0, sizeof(pt_l1));
    memset(pt_l0, 0, sizeof(pt_l0));

    root_page_table = pt_l2;

    /* VPN[2] for 0x80000000 is (0x80000000 >> 30) & 0x1ff = 2 */
    pt_l2[2] = ptd_create((uintptr_t)pt_l1 >> RISCV_PGSHIFT);

    for (size_t i = 0; i < SV39_L0_PAGES; i++) {
        pt_l1[i] = ptd_create((uintptr_t)pt_l0[i] >> RISCV_PGSHIFT);
        for (size_t j = 0; j < 512; j++) {
            uintptr_t va = 0x80000000ULL + (i << 21) + (j << 12);
            uintptr_t ppn = va >> RISCV_PGSHIFT;
            /* Mark all benchmark/user/host pages U|R|W|X|A|D|V so both S-mode (with SUM=1)
               and U-mode can execute/access, while SPEAR-V hardware tags enforce enclave isolation! */
            int perms = PTE_R | PTE_W | PTE_X | PTE_U | PTE_A | PTE_D;
            pt_l0[i][j] = pte_create(ppn, perms);
        }
    }
}

void init_other_hart(uintptr_t hartid, uintptr_t dtb) {
    (void)hartid;
    (void)dtb;
    while (1) {
        asm volatile ("wfi");
    }
}

void sm_platform_init(uint64_t dram_base, uint64_t dram_size) {
    /* Force console output through uart_putchar -> semihosting */
    uart = 1;

    sm_init_hls();

    /* Enable FPU and user/supervisor cycle/instret counters */
    uintptr_t mstatus = read_csr(mstatus);
    mstatus |= MSTATUS_FS;
    write_csr(mstatus, mstatus);
    write_csr(fcsr, 0);

    write_csr(mcounteren, -1UL);
    write_csr(scounteren, -1UL);

    /* Configure PMP entry 0 to allow RWX on full physical address space */
    uintptr_t pmpc = PMP_NAPOT | PMP_R | PMP_W | PMP_X;
    write_csr(pmpaddr0, -1UL);
    write_csr(pmpcfg0, pmpc);

    /* Delegate standard traps to S-mode if needed, keeping SPEAR-V traps (25..31) and illegal insn (2) in M-mode */
    write_csr(mideleg, MIP_SSIP | MIP_STIP | MIP_SEIP);
    write_csr(medeleg, 0);

    /* Initialize memory parameters and SPEAR-V tag store in MTAG0 */
    mem_base = dram_base;
    mem_size = dram_size;
    mem_size_final = dram_size;

    tag_init(mem_base, mem_size, MTAG0, 0);

    /* Build Sv39 4KiB page tables */
    setup_sv39_page_tables();
}
