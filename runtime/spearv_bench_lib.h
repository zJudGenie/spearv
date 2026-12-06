#ifndef SPEARV_BENCH_LIB_H
#define SPEARV_BENCH_LIB_H

#include <stdint.h>
#include <stddef.h>
#include "encoding.h"
#include "tag_api.h"

/* Read hardware CPU cycle counter */
static inline uint64_t get_cycles(void) {
    uint64_t cycle;
    asm volatile ("rdcycle %0" : "=r" (cycle));
    return cycle;
}

/* Read hardware instruction retired counter */
static inline uint64_t get_instret(void) {
    uint64_t instret;
    asm volatile ("rdinstret %0" : "=r" (instret));
    return instret;
}

/*
 * gem5 pseudo-instructions on custom-3 (opcode 0x7b, funct3 = 0):
 *   M5FUNC = bits[31:25]:
 *     0x00 -> mtrap (SPEAR-V Security Monitor API call)
 *     0x21 -> m5_exit(delay)
 *     0x40 -> m5_reset_stats(delay, period)
 *     0x41 -> m5_dump_stats(delay, period)
 */
static inline void m5_reset_stats(uint64_t delay, uint64_t period) {
    register uint64_t a0 asm("a0") = delay;
    register uint64_t a1 asm("a1") = period;
    asm volatile (".word 0x8000007b" : "+r"(a0) : "r"(a1) : "memory");
}

static inline void m5_dump_stats(uint64_t delay, uint64_t period) {
    register uint64_t a0 asm("a0") = delay;
    register uint64_t a1 asm("a1") = period;
    asm volatile (".word 0x8200007b" : "+r"(a0) : "r"(a1) : "memory");
}

static inline void m5_exit(uint64_t delay) {
    register uint64_t a0 asm("a0") = delay;
    asm volatile (".word 0x4200007b" : "+r"(a0) : : "memory");
    while (1) {
        asm volatile ("wfi");
    }
}

/* RISC-V Semihosting magic sequence (works in any privilege mode & inside enclave) */
#define SEMIHOSTING_SYS_WRITEC 0x03
#define SEMIHOSTING_SYS_WRITE0 0x04

static inline long semihosting_call(long op, void *arg) {
    register long a0 asm("a0") = op;
    register void *a1 asm("a1") = arg;
    asm volatile (
        ".option push\n"
        ".option norvc\n"
        "slli x0, x0, 0x1f\n"
        "ebreak\n"
        "srai x0, x0, 7\n"
        ".option pop\n"
        : "+r"(a0)
        : "r"(a1)
        : "memory"
    );
    return a0;
}

static inline void print_char(char c) {
    volatile char ch = c;
    semihosting_call(SEMIHOSTING_SYS_WRITEC, (void *)&ch);
}

static inline void print_str(const char *str) {
    while (*str) {
        print_char(*str++);
    }
}

static inline void print_num(uint64_t val) {
    char buf[32];
    int i = 0;
    if (val == 0) {
        print_char('0');
        return;
    }
    while (val > 0) {
        buf[i++] = '0' + (val % 10);
        val /= 10;
    }
    while (i > 0) {
        print_char(buf[--i]);
    }
}

static inline void print_hex(uint64_t val) {
    print_char('0');
    print_char('x');
    for (int i = 60; i >= 0; i -= 4) {
        uint8_t nibble = (val >> i) & 0xf;
        print_char(nibble < 10 ? ('0' + nibble) : ('a' + nibble - 10));
    }
}

#endif // SPEARV_BENCH_LIB_H
