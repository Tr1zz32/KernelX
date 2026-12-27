
project(
    'protokernel',
    'c',
    version: '0.1.0',
    meson_version: '>=1.3.0',
    default_options: [
        'c_std=c17',
        'warning_level=3',
        'buildtype=debug',
    ],
)

if get_option('pl011')
    add_project_arguments('-DCONFIG_PL011', language: 'c')
endif

if get_option('kernel_debug')
    add_project_arguments('-DKERNEL_DEBUG', language: 'c')
endif
if get_option('tests')
    add_project_arguments('-DCONFIG_TESTS', language: 'c')
endif
# Target architecture
target_arch = 'aarch64-none-elf'

cc = meson.get_compiler('c')

# Compiler flags
common_flags = [
    '--target=' + target_arch,
    '-march=armv8-a',

    '-ffreestanding',
    '-fno-builtin',
    '-fno-stack-protector',

    '-fno-pic',
    '-fno-pie',
    '-fno-common',

    '-fno-unwind-tables',
    '-fno-asynchronous-unwind-tables',

    '-Wall',
    '-Wextra',
    '-Wpedantic',
    '-mgeneral-regs-only', 
    '-mstrict-align',
]

add_project_arguments(
    common_flags,
    language: 'c',
)

# Linker flags
add_project_link_arguments(
    '-nostdlib',
    '-static',
    '-no-pie',
    '-fuse-ld=lld',
    '-Wl,--build-id=none',
    '-Wl,-T,' + meson.current_source_dir() / 'linker.ld',
    '-Wl,-Map=' + meson.current_build_dir() / 'kernel.map',
    language: 'c',
)

# Include directories
inc = include_directories('include')

# Kernel sources
kernel_sources = files(
    'boot/entry.S',
    'kernel/main.c',
    'kernel/fdt.c',
    'drivers/uart/pl011.c',
    'drivers/virtio/virtio_blk.c',
    'tests/test_virtio_blk.c',
    'fs/vfs.c',
    'fs/kfs1/kfs1.c',
    'kernel/std/memcpy.S',
    'kernel/std/memset.S',
    'kernel/printk.c',
    'kernel/kmalloc.c',
    'fs/claude/relativefs/relativefs.c',
)
# mkfs.relativefs: corre en tu Linux, sin los args del kernel
hostcc = find_program('cc')   # omite esta línea si ya la tienes

custom_target('mkfs.relativefs',
  input: 'tools/mkfs.relativefs.c',
  output: 'mkfs.relativefs',
  depfile: 'mkfs.relativefs.d',
  command: [hostcc, '-O2', '-Wall',
            '-idirafter', meson.project_source_root() / 'include',
            '-MD', '-MF', '@DEPFILE@',
            '@INPUT@', '-o', '@OUTPUT@'],
  build_by_default: true)

# Kernel ELF
executable(
    'kernel.elf',
    kernel_sources,
    include_directories: inc,
    link_language: 'c',
    install: false,
)
