/*
 * SPDX-License-Identifier: MIT
 */
ENTRY(_start)

MEMORY
{
    SLOT (rx) : ORIGIN = 0x6000 + firmware_slot * 304K, LENGTH = 304K
    /* WHY: The last 16 bytes of SRAM stay out: the bootloader reads its restart request there after a reset. */
    CODE (rwx) : ORIGIN = 0x20178000, LENGTH = 32K - 16
}

SECTIONS
{
    .boot : { KEEP(*(.boot)) . = ALIGN(4); } > SLOT

    .image : ALIGN(4)
    {
        _image_start = .;
        *(.text .text.* .rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(4);
        *(.data .data.* .sdata .sdata.*)
        . = ALIGN(4);
        _image_end = .;
    } > CODE AT > SLOT
    _image_load = LOADADDR(.image);

    .bss (NOLOAD) : ALIGN(4)
    {
        _bss_start = .;
        *(.sbss .sbss.* .bss .bss.* COMMON)
        . = ALIGN(4);
        _bss_end = .;
    } > CODE

    _stack_top = ORIGIN(CODE) + LENGTH(CODE);
    ASSERT(_stack_top - _bss_end >= 4K, "stack has less than 4 KiB")

    /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.eh_frame*) *(.note*) }
}
