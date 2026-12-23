/* The start of test/board_run.c without an operating system, on qemu's machine
 * "sim": it begins at the ROM with the windows of registers and the exceptions
 * not set up. A timer's interrupt sets paot_stop; any other exception ends the
 * program with the number 100 + its cause. */
    .section .first, "ax"
    .global _reset
_reset:
    j 1f
    .section .reset, "ax"
    .literal_position
1:  movi a0, 0
    wsr.intenable a0
    movi a2, _vectors
    wsr.vecbase a2
    movi a2, 1
    wsr.windowstart a2
    wsr.windowbase a0
    rsync
    movi a2, 1
    wsr.cpenable a2
    movi a2, 0x40020               /* windows on, "user" vector, all interrupts */
    wsr.ps a2
    rsync
    movi a0, 0
    movi a1, _stack
    movi a2, begin
    callx4 a2

    .section .vectors, "ax"
    .global _vectors
_vectors:
    /* what the manual gives for each: a4 */
    .org 0x00
    s32e a0, a5, -16
    s32e a1, a5, -12
    s32e a2, a5, -8
    s32e a3, a5, -4
    rfwo
    .org 0x40
    l32e a0, a5, -16
    l32e a1, a5, -12
    l32e a2, a5, -8
    l32e a3, a5, -4
    rfwu
    .org 0x80                      /* a8 */
    s32e a0, a9, -16
    l32e a0, a1, -12
    s32e a1, a9, -12
    s32e a2, a9, -8
    s32e a3, a9, -4
    s32e a4, a0, -32
    s32e a5, a0, -28
    s32e a6, a0, -24
    s32e a7, a0, -20
    rfwo
    .org 0xc0
    l32e a0, a9, -16
    l32e a1, a9, -12
    l32e a2, a9, -8
    l32e a7, a1, -12
    l32e a3, a9, -4
    l32e a4, a7, -32
    l32e a5, a7, -28
    l32e a6, a7, -24
    l32e a7, a7, -20
    rfwu
    .org 0x100                     /* a12 */
    s32e a0, a13, -16
    l32e a0, a1, -12
    s32e a1, a13, -12
    s32e a2, a13, -8
    s32e a3, a13, -4
    s32e a4, a0, -48
    s32e a5, a0, -44
    s32e a6, a0, -40
    s32e a7, a0, -36
    s32e a8, a0, -32
    s32e a9, a0, -28
    s32e a10, a0, -24
    s32e a11, a0, -20
    rfwo
    .org 0x140
    l32e a0, a13, -16
    l32e a1, a13, -12
    l32e a2, a13, -8
    l32e a11, a1, -12
    l32e a3, a13, -4
    l32e a4, a11, -48
    l32e a5, a11, -44
    l32e a6, a11, -40
    l32e a7, a11, -36
    l32e a8, a11, -32
    l32e a9, a11, -28
    l32e a10, a11, -24
    l32e a11, a11, -20
    rfwu
    .org 0x300
    j _exception
    .org 0x340
    j _exception
    .org 0x3c0
    movi a3, 99
    j _end_with

    .text
    .align 4
    .literal_position
_exception:
    wsr.excsave1 a2
    rsr.exccause a2
    beqi a2, 4, 1f
    beqi a2, 1, 2f
    addi a3, a2, 100
_end_with:
    movi a2, 1
    simcall
1:  movi a2, 0
    wsr.intenable a2
    movi a2, paot_stop
    s32i a3, a2, 4
    movi a3, 1
    s8i a3, a2, 0
    l32i a3, a2, 4
    rsr.excsave1 a2
    rfe
    /* "syscall": longjmp wants all windows of registers in the stack */
2:  movi a2, spilled
    s32i a3, a2, 4
    rsr.epc1 a3
    addi a3, a3, 3
    s32i a3, a2, 0
    l32i a3, a2, 4
    movi a2, 3f
    wsr.epc1 a2
    rsync
    rsr.excsave1 a2
    rfe
3:  and a12, a12, a12
    rotw 3
    and a12, a12, a12
    rotw 3
    and a12, a12, a12
    rotw 3
    and a12, a12, a12
    rotw 3
    and a12, a12, a12
    rotw 4
    movi a8, spilled               /* longjmp has nothing in a8 there */
    l32i a8, a8, 0
    jx a8

    .bss
    .align 4
spilled:
    .space 8
