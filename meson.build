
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
)

# Kernel ELF
executable(
    'kernel.elf',
    kernel_sources,
    include_directories: inc,
    link_language: 'c',
    install: false,
)

