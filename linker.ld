OUTPUT_FORMAT(elf64-littleaarch64)
OUTPUT_ARCH(aarch64)
ENTRY(_start)
KERNEL_BASE = 0x40080000;
SECTIONS
{
    . = KERNEL_BASE;
    __kernel_start = .;
    .text.boot : ALIGN(16)
    {
        KEEP(*(.text.boot))
    }
    .text : ALIGN(4096)
    {
        *(.text .text.*)
    }
    .rodata : ALIGN(4096)
    {
        *(.rodata .rodata.*)
    }
    .data : ALIGN(4096)
    {
        *(.data .data.*)
    }
.bss (NOLOAD) : ALIGN(4096)
{
    __bss_start = .;

    *(.bss .bss.*)
    *(COMMON)

    . = ALIGN(16);
    __stack_bottom = .;
    . += 16384;
    __stack_top = .;

    __bss_end = .;
}
    . = ALIGN(4096);
    __kernel_end = .;
    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
