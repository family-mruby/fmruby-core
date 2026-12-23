SECTIONS
{
  . = 0;
  .text : { *(.paot_head) *(.text .text.*) *(.rodata .rodata.* .srodata .srodata.*) }
  .bad : { *(.data .data.* .sdata .sdata.* .bss .bss.* .sbss .sbss.* COMMON) *(.got .got.*) }
  ASSERT(SIZEOF(.bad) == 0, "the blob must have no data")
  /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.note*) *(.eh_frame*) }
}
