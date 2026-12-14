# Aryntra OS

Aryntra OS is an experimental, capability-oriented operating system kernel targeting x86-64 hardware, implementing a modular microkernel design with strict hardware and bootloader abstraction.

## Current Milestone

* **Milestone:** MS-03.1 — Interrupt & Timer Infrastructure (LAPIC, I/O APIC, IRQ Dispatch, LAPIC Periodic Timer)
* **Boot Protocol:** Limine v8.7.0 (64-bit Higher-Half Direct Map Protocol)
* **Firmware Support:** Dual Boot Parity — Legacy BIOS (SeaBIOS) and UEFI (OVMF/EDK2) reaching the same kernel ELF entry and handoff contract.
* **Memory Management:** Native 4 KiB bitmap physical frame allocator (PMM) and 4-level x86-64 virtual memory manager (VMM) with HHDM translation and uncacheable MMIO page mapping.
* **CPU Descriptors & Interrupts:** GDT, TSS (IST1 double-fault stack), IDT (256 gates), Local APIC, I/O APIC routing, and LAPIC periodic hardware timer.

## Architecture & Boot Pipeline

```text
           [ Firmware Layer ]
     +-------------+-------------+
     | Legacy BIOS |    UEFI     |
     |  (SeaBIOS)  |   (OVMF)    |
     +------+------+------+------+
            |             |
            v             v
   [ Limine Bootloader v8.7.0 ]
(bios-install MBR / EFI/BOOT/BOOTX64.EFI)
            |
            v
[ 64-bit Limine HHDM Kernel Protocol ]
            |
            v
[ Aryntra Kernel: build/aryntra_kernel.elf ]
boot/entry.asm -> boot/handoff.cpp -> kernel/main.cpp
            |
            v
   [ Internal BootInfo Contract ]
COM1 Diagnostics · Normalized Memory Map
            |
            v
[ Native Memory Management (MS-02.3) ]
PMM (Bitmap Frame Allocator) · VMM (4-Level Paging & Mapping)
            |
            v
[ CPU Descriptors & Exceptions (MS-02.4) ]
GDT · TSS (IST1) · IDT (256 Gates) · Controlled #PF Triage
            |
            v
[ Interrupt & Timer Infrastructure (MS-03.1) ]
Local APIC · I/O APIC Routing · IRQ Dispatch · LAPIC Timer · Safe Halt

```

## Quick Start & Verification

Ensure LLVM (`clang++`, `ld.lld`), NASM, Rust (nightly/stable with `x86_64-unknown-none`), QEMU x86-64, and OVMF are installed.

```bash
# Full build and dual-firmware verification (M-01 + Kernel + BIOS + UEFI)
python tools/build.py --target all

# Independent BIOS boot verification (SeaBIOS -> Limine -> Aryntra)
python tools/build.py --target boot-verify

# Independent UEFI boot verification (OVMF -> Limine -> Aryntra)
python tools/build.py --target uefi-verify

# Run interactive QEMU session under BIOS
python tools/build.py --target run

# Run interactive QEMU session under UEFI
python tools/build.py --target run-uefi

# Clean build artifacts
python tools/build.py --target clean

```

## Architecture Documentation & Decisions

* **Governance & Principles:** `docs/governance/ENGINEERING_RULES.md`
* **Toolchain Strategy:** `docs/decisions/ADR-0001-TOOLCHAIN-AND-BUILD-STRATEGY.md`
* **Boot Protocol:** `docs/decisions/ADR-0002-BOOTLOADER-AND-BOOT-PROTOCOL.md`
* **Milestone MS-02.1 Report:** `docs/sprints/MS02.1/sprint_completion_report.md`
* **Milestone MS-02.2 Report:** `docs/sprints/MS02.2/sprint_completion_report.md`
* **Milestone MS-02.3 Report:** `docs/sprints/MS02.3/sprint_completion_report.md`
* **Milestone MS-02.4 Report:** `docs/sprints/MS02.4/sprint_completion_report.md`
* **Milestone MS-03.1 Report:** `docs/sprints/MS03.1/sprint_completion_report.md`