# MS-02.1 Technical Decisions & Architecture Notes

## 1. Bootloader Selection & Protocol

As recorded in **ADR-0002**, Limine (pinned to `v8.7.0`) was selected over GRUB/Multiboot2 and direct UEFI:

* Native direct handoff in 64-bit Long Mode with paging and GDT active.
* Same `elf64-x86-64` binary target functions across BIOS and UEFI.
* Higher-Half Direct Map (HHDM) provided automatically.

## 2. Boundary Isolation: Bootloader vs. Kernel

A strict two-layer boundary was established:

* `boot/limine.h` and `boot/handoff.cpp`: The only translation units allowed to reference Limine protocol headers.
* `kernel/include/boot_info.hpp`: Defines `aryntra::boot::BootInfo`, containing only primitive, bootloader-independent data.
* `kernel/main.cpp`: Consumes `const aryntra::boot::BootInfo&` with zero Limine `#include` dependencies.

## 3. Dedicated Kernel Stack & CPU Control Register Setup

Although Limine provides a temporary stack, Aryntra does not rely on foreign stack state:

* `boot/entry.asm` immediately reserves 64 KiB in `.bss` (`kernel_boot_stack_top`).
* It clears `CR0.EM`, sets `CR0.MP`, and sets `CR4.OSFXSR | CR4.OSXMMEXCPT` to ensure SSE/FPU state is deterministic.
* Early C++ compilation units use `-mcmodel=kernel` and `-mgeneral-regs-only` to ensure general-purpose register stability during bring-up.

## 4. Linker Architecture & Dual Script Strategy

* `scripts/linker/prototype.ld`: Retained for `build/aryntra_prototype.elf` at `0x100000` to preserve M-01 baseline CI verification.
* `scripts/linker/kernel.ld`: Places `.limine_requests`, `.text`, `.rodata`, `.data`, and `.bss` at canonical higher-half virtual base `0xFFFFFFFF80000000`.

## 5. Pure-Python FAT16 Disk Image Packager with VFAT LFN

To eliminate fragile host dependencies like `xorriso`, `grub-mkrescue`, and `mtools`:

* `tools/build.py` constructs a raw MBR-partitioned 64 MiB FAT16 disk image using Python standard library `struct` and `bytearray`.
* Implements standard VFAT Long File Name (LFN) directory entries (attribute `0x0F`) so files like `limine-bios.sys` and `aryntra_kernel.elf` are resolved seamlessly by bootloader filesystem parsers.