/* Auto-generated configuration for SPEAR-V bare-metal Security Monitor */
#ifndef _RISCV_PK_CONFIG_H
#define _RISCV_PK_CONFIG_H

#define MEM_START 0x80000000
/* Do not define ZERO_BSS so do_reset does not overwrite .text/.data between _fbss and _end! */

/* Compatibility aliases for older RISC-V binutils gas */
#ifndef mbadaddr
#define mbadaddr mtval
#endif
#ifndef sbadaddr
#define sbadaddr stval
#endif
#ifndef sptbr
#define sptbr satp
#endif

#endif /* _RISCV_PK_CONFIG_H */
