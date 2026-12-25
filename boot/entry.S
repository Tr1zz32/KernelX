    .section .text.boot
    .global _start
    .type _start, %function

_start:
    // QEMU/UEFI deja el puntero al DTB en x0: guardarlo antes de tocar nada.
    adrp x19, boot_dtb_ptr
    add x19, x19, :lo12:boot_dtb_ptr
    str x0, [x19]

    ldr x0, =__bss_start
    ldr x1, =__bss_end

1:
    cmp x0, x1
    b.hs 2f
    str xzr, [x0], #8
    b 1b

2:
    ldr x0, =__stack_top
    mov sp, x0

    ldr x0, [x19]
    bl kernel_main

3:
    wfe
    b 3b

    .section .data.boot_dtb, "aw"
    .global boot_dtb_ptr
    .type boot_dtb_ptr, %object
boot_dtb_ptr:
    .quad 0
