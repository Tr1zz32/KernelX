    .section .text.boot
    .global _start
    .type _start, %function

_start:
    // Con -kernel ELF, QEMU puede entrar con x0=0; el boot protocol Linux
    // (imagen raw) si deja el DTB en x0. Guardar x0 y, si viene en cero,
    // usar la direccion del FDT generado por QEMU virt: 0x40000000.
    mov x20, x0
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

    mov x0, x20
    cbz x0, 4f
    str x0, [x19]
    b 5f
4:
    movz x0, #0x4000, lsl #16
    str x0, [x19]
5:
    bl kernel_main

3:
    wfe
    b 3b

    .section .data.boot_dtb, "aw", @progbits
    .global boot_dtb_ptr
    .type boot_dtb_ptr, %object
boot_dtb_ptr:
    .quad 0
