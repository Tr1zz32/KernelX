#!/bin/zsh
meson compile -C build
llvm-objcopy -O binary build/kernel.elf kernel.bin
qemu-system-aarch64 -machine virt -cpu cortex-a57 -m 512 -nographic -serial mon:stdio -kernel kernel.bin -drive file=disk.img,if=none,format=raw,id=hd0 -device virtio-blk-device,drive=hd0


