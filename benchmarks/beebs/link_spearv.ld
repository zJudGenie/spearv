OUTPUT_ARCH( "riscv" )
ENTRY( reset_vector )

SECTIONS
{
  . = 0x80000000;
  _ftext = .;

  .text.normal : {
    *(.text.init)
    *(.text.normal*)
    *(.rodata.normal*)
    *(.srodata.normal*)
    *(.data.normal*)
    *(.sdata.normal*)
  }

  . = ALIGN(0x1000);
  _etext = .;

  .htif : {
    PROVIDE( __htif_base = . );
    *(.htif)
  }

  . = ALIGN(0x1000);
  _fdata = .;
  .data.host : {
    *(.dtb)
  }
  _edata = .;

  . = ALIGN(0x1000);
  _fbss = .;
  _bss_start = .;
  .bss.normal : {
    *(.bss.normal*)
    *(.sbss.normal*)
  }

  . = ALIGN(0x1000);
  _statuspage_va = .;
  . = . + 0x1000;

  /* Enclave code, rodata, data, and bss ( strictly support.o, main_beebs_*.o, and benchmark.o ) */
  . = ALIGN(0x8000);
  _enclave_code_start = .;
  .enclave.text : {
    *(.text.enclave_entry)
    *main_*.o(.text* .rodata* .srodata*)
    *support.o(.text* .rodata* .srodata*)
    *bench_target.o(.text* .rodata* .srodata*)
  }
  . = ALIGN(0x1000);
  .enclave.data : {
    *main_*.o(.data* .sdata*)
    *support.o(.data* .sdata*)
    *bench_target.o(.data* .sdata*)
  }
  . = ALIGN(0x1000);
  .enclave.bss : {
    *main_*.o(.bss* .sbss* COMMON)
    *support.o(.bss* .sbss* COMMON)
    *bench_target.o(.bss* .sbss* COMMON)
  }
  . = ALIGN(0x1000);
  _enclave_code_end = .;

  . = ALIGN(0x8000);
  _enclave_stack_bottom = .;
  . = . + 0x8000;
  _enclave_stack_top = .;
  _enclave_data_end = .;

  /* Remaining Security Monitor & runtime sections placed in untrusted/M-mode memory */
  . = ALIGN(0x1000);
  .sm.text : {
    *(.text*)
    *(.rodata*)
    *(.srodata*)
  }
  . = ALIGN(0x1000);
  .sm.data : {
    *(.data*)
    *(.sdata*)
  }
  . = ALIGN(0x1000);
  .sm.bss : {
    *(.bss*)
    *(.sbss*)
    *(COMMON)
  }

  . = ALIGN(0x8000);
  _normal_stack_bottom = .;
  . = . + 0x8000;
  _normal_stack_top = .;
  _stack_top = _normal_stack_top;

  . = ALIGN(0x1000);
  _end = .;
}
