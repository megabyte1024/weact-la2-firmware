/*
 * SPDX-License-Identifier: MIT
 */
    .section .boot, "ax", @progbits
    .globl _start
_start:
    csrw mie, zero
    csrci mstatus, 8
    la sp, _stack_top

    li t0, 0x123703E1
    csrw 0xBC0, t0

    la a0, _image_load
    la a1, _image_start
    la a2, _image_end
1:  bgeu a1, a2, 2f
    lw t0, 0(a0)
    sw t0, 0(a1)
    addi a0, a0, 4
    addi a1, a1, 4
    j 1b
2:  la a0, _bss_start
    la a1, _bss_end
3:  bgeu a0, a1, 4f
    sw zero, 0(a0)
    addi a0, a0, 4
    j 3b
4:  fence.i
    la t0, trap_entry
    csrw mtvec, t0
    la t0, firmware_main
    jr t0

    .section .text.trap_entry, "ax", @progbits
    .align 6
    .globl trap_entry
trap_entry:
    la sp, _stack_top
    j on_trap
