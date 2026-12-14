# Aryntra OS — Architecture & Roadmap Overview

Aryntra OS is an experimental, capability-oriented microkernel operating system for x86-64 architecture.

## Roadmap & Milestone Status

| Milestone | Name | Focus | Status |
|---|---|---|---|
| **M-00** | Environment & Workspace Baseline | Toolchain, directory structure, governance | **Completed** (`v-M-00`) |
| **M-01** | Multi-Language Runtime Prototype | NASM, Clang++, Rust freestanding linking | **Completed** (`v-M-01`) |
| **MS-02.1** | Boot-to-Kernel Execution | Limine BIOS boot, higher-half ELF64 entry, BootInfo contract | **Completed** (`v-M-02.1`) |
| **MS-02.2** | UEFI Boot Validation | Dual BIOS/UEFI boot parity, OVMF validation, automated CI | **Completed** (`v-M-02.2`) |
| **MS-02.3** | Physical & Virtual Memory Management | PMM (bitmap frame allocator), VMM (4-level paging, HHDM mappings) | **Completed** (`v-M-02.3`) |
| **MS-02.4** | CPU Descriptors & Exception Handling | GDT, TSS, IDT, ISRs, early fault triage | **Completed** (`v-M-02.4`) |
| **MS-03.1** | Interrupt & Timer Infrastructure | LAPIC, IOAPIC routing, IRQ dispatch, LAPIC timer | **Completed** (`v-M-03.1`) |

## Boot Architecture (MS-02.1 - MS-02.3)

```text
    Legacy BIOS (SeaBIOS)                 UEFI (OVMF/EDK2)
             │                                   │
             ▼                                   ▼
    Limine Stage 1 (MBR)             Limine EFI (BOOTX64.EFI)
             │                                   │
             └─────────────────┬─────────────────┘
                               │
                               ▼
               Limine Protocol Engine (v8.7.0)
                               │
                 Higher-Half ELF64 Kernel
                 build/aryntra_kernel.elf
                               │
                               ▼
             Kernel Entry Point (boot/entry.asm)
                               │
                               ▼
             Boot Handoff (boot/handoff.cpp)
             (Translates Limine data -> BootInfo)
                               │
                               ▼
             Kernel Operational (kernel/main.cpp)
             [COM1 Diagnostics, PMM Frames, VMM Paging, Safe Halt]
```

## Memory Management Architecture (MS-02.3)
```text
BootInfo.memory_map (normalized MemoryRegion array, up to 128 entries)
        |
        v
PhysicalMemoryManager (PMM) - kernel/memory/physical_memory.cpp
  - 4 KiB bitmap frame allocator (default-deny initialization)
  - Protects: frame 0, kernel image/stack, PMM bitmap metadata,
    KernelAndModules regions, and all non-Usable memory
        |
        |  allocate_frame() / release_frame()
        v
VirtualMemoryManager (VMM) - kernel/memory/virtual_memory.cpp
  - Attaches to the active CR3 PML4 (Limine-provided, preserved)
  - translate(): 4-level walk incl. 1 GiB / 2 MiB huge pages
  - map_page()/unmap_page(): PMM-backed table frames + invlpg
```
- Contracts: `kernel/include/memory/` (`memory_types.hpp`, `physical_memory.hpp`, `virtual_memory.hpp`)
- Sprint evidence: `docs/sprints/MS02.3/`
