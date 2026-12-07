/*
 * GNU ld script fragment (INSERT AFTER .bss) to isolate BEEBS enclave code,
 * rodata, data, and bss into a contiguous 4KiB-aligned region in a Linux ELF.
 */
SECTIONS
{
  . = ALIGN(0x1000);
  __enclave_start = .;

  .enclave.text : ALIGN(0x1000) {
    *(.text.enclave_entry)
    *support_linux.o(.text* .rodata* .srodata*)
    *_linux_bench.o(.text* .rodata* .srodata*)
  }

  . = ALIGN(0x1000);
  __enclave_text_end = .;
  __enclave_data_start = .;
  .enclave.data : ALIGN(0x1000) {
    *(.data.enclave*)
    *support_linux.o(.data* .sdata*)
    *_linux_bench.o(.data* .sdata*)
  }

  . = ALIGN(0x1000);
  .enclave.bss : ALIGN(0x1000) {
    *support_linux.o(.bss* .sbss* COMMON)
    *_linux_bench.o(.bss* .sbss* COMMON)
  }

  . = ALIGN(0x1000);
  __enclave_end = .;
}
INSERT AFTER .bss;
