/* The memories of qemu's machine "sim" with the ESP32-S3's CPU. The machine
 * code to test goes to 0x42000000, where test/board_run.c puts it. */
MEMORY
{
    rom (rx) : ORIGIN = 0x50000000, LENGTH = 64K
    code (rx) : ORIGIN = 0x40000000, LENGTH = 32M
    data (rw) : ORIGIN = 0x3c000000, LENGTH = 64M
}
ENTRY(_reset)
PHDRS { rom PT_LOAD; code PT_LOAD; data PT_LOAD; }
SECTIONS
{
    .reset : { *(.first) *(.reset.literal) *(.reset) } > rom :rom
    .text : { KEEP(*(.vectors)) *(.literal .literal.* .text .text.*) } > code :code
    .data : { *(.rodata .rodata.* .srodata* .eh_frame .gcc_except_table* .xt_except_table) *(.data .data.*) } > data :data
    .bss : { *(.bss .bss.* COMMON) . = ALIGN(16); . += 256K; _stack = .; } > data :data
}
