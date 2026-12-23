/* The blob starts with the offset of each function (enum PAOT_FN_*). */
    .section .paot_head, "a"
    .globl paot_head
paot_head:
    .word paot_nop - paot_head
    .word paot_advance - paot_head
    .word paot_fft_raw - paot_head
    .word paot_fft_ary - paot_head
