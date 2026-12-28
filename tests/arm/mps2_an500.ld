/* The emulated board: QEMU's mps2-an500, which has a Cortex-M7 like the Seed3. */
MEMORY
{
  CODE (rx)  : ORIGIN = 0x00000000, LENGTH = 4M
  RAM (rwx)  : ORIGIN = 0x20000000, LENGTH = 4M
  SLOW (rwx) : ORIGIN = 0x60000000, LENGTH = 16M
}

SECTIONS
{
  .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) KEEP(*(.init)) KEEP(*(.fini)) } > CODE
  .ARM.extab : { *(.ARM.extab*) } > CODE
  .ARM.exidx : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } > CODE
  .init_array :
  {
    __preinit_array_start = .; KEEP(*(.preinit_array*)) __preinit_array_end = .;
    __init_array_start = .; KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array*)) __init_array_end = .;
    __fini_array_start = .; KEEP(*(.fini_array*)) __fini_array_end = .;
  } > CODE
  .data : { data_start = .; *(.data*) . = ALIGN(4); data_end = .; } > RAM AT > CODE
  data_source = LOADADDR(.data);
  .bss : { bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); bss_end = .; } > RAM
  end = bss_end;
  stack_top = ORIGIN(RAM) + LENGTH(RAM);
  heap_start = ORIGIN(SLOW);
  heap_end = ORIGIN(SLOW) + LENGTH(SLOW);
}
