/* The image of a .fnl: one piece, code first, no variables (fnl.rb). The two
 * places the loader looks for come before the other constants. */
SECTIONS
{
  . = NLIB_BASE;
  .image : ALIGN(4096) {
    *(.literal .literal.* .text .text.*)
    . = ALIGN(8);
    nlib_text_end = .;
    fmrb_nlib_host = .;
    QUAD(0)
    KEEP(*(.rodata.fmrb_nlib_funcs))
    nlib_funcs_end = .;
    *(.rodata .rodata.* .srodata .srodata.*)
    *(.data.rel.ro .data.rel.ro.*)
    . = ALIGN(8);
  }
  .variables : { *(.data .data.* .sdata .sdata.* .bss .bss.* .sbss .sbss.* COMMON .got .got.* .plt .plt.* .init_array* .tdata* .tbss*) }
  /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.xt.*) *(.xtensa.info) *(.note*) *(.eh_frame*) *(.rela*) }
}
