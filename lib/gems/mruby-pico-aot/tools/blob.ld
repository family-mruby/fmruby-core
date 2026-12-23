/* A compiled file's image: one piece, pointers in the tables, no variables */
SECTIONS
{
  . = PAOT_BASE;
  .image : ALIGN(16) {
    *(.literal .literal.* .text .text.*)
    paot_text_end = .;
    *(.rodata .rodata.* .srodata .srodata.*)
    . = ALIGN(8);
    *(.data.rel.ro .data.rel.ro.*)
    . = ALIGN(8);
  }
  .bad : { *(.data .data.* .sdata .sdata.* .bss .bss.* .sbss .sbss.* COMMON .got .got.* .plt .plt.* .init_array* .tdata* .tbss*) }
  ASSERT(SIZEOF(.bad) == 0, "paotblob: the code must have no variables")
  /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.xt.*) *(.xtensa.info) *(.note*) *(.eh_frame*) *(.rela*) }
}
