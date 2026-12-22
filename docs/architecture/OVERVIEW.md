# Aryntra OS — Architecture & Roadmap Overview

Aryntra OS is an experimental, capability-oriented microkernel operating system for x86-64 architecture.

## Roadmap & Milestone Status

| Milestone | Name | Focus | Status |
| :--- | :--- | :--- | :--- |
| **M-00** | Environment & Workspace Baseline | Toolchain, directory structure, governance | **Completed** (`v-M-00`) |
| **M-01** | Multi-Language Runtime Prototype | NASM, Clang++, Rust freestanding linking | **Completed** (`v-M-01`) |
| **MS-02.1** | Boot-to-Kernel Execution | Limine BIOS boot, higher-half ELF64 entry, BootInfo contract | **Completed** (`v-M-02.1`) |
| **MS-02.2** | UEFI Boot Validation | Dual BIOS/UEFI boot parity, OVMF validation, automated CI | **Completed** (`v-M-02.2`) |
| **MS-02.3** | Physical & Virtual Memory Management | PMM (bitmap frame allocator), VMM (4-level paging, HHDM mappings) | **Completed** (`v-M-02.3`) |
| **MS-02.4** | CPU Descriptors & Exception Handling | GDT, TSS, IDT, ISRs, early fault triage | **Completed** (`v-M-02.4`) |
| **MS-03.1** | Interrupt & Timer Infrastructure | LAPIC, IOAPIC routing, IRQ dispatch, LAPIC timer | **Completed** (`v-M-03.1`) |
| **MS-03.2** | Kernel Heap & Dynamic Memory Allocator | Two-layer backing regions, boundary-tag free-list allocator | **Completed** (`v-M-03.2`) |
| **MS-03.3** | Task & Thread Foundation | TCBs, `ThreadContext`, kernel stacks, execution registry | **Completed** (`v-M-03.3`) |
| **MS-03.4** | Kernel Stack Guard Pages & VMM Hardening | Dedicated PMM-backed stack window (PML4 352), unmapped guard pages, allocation-free `#PF` triage | **Completed** (`v-M-03.4`) |

---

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

---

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

* **Contracts:** `kernel/include/memory/` (`memory_types.hpp`, `physical_memory.hpp`, `virtual_memory.hpp`)
* **Sprint evidence:** `docs/sprints/MS02.3/`

---

## Kernel Heap & Dynamic Memory Allocator (MS-03.2)

The kernel heap subsystem provides dynamic, byte-granularity memory allocation to higher-half kernel components. It is designed as a two-layer architecture:

1. **Layer 1: Backing Region Provider (`HeapRegion`)**
* Allocates contiguous blocks of physical frames from the Physical Memory Manager (PMM).
* Maps pages into the canonical virtual reservation window starting at `0xFFFFA00000000000` (PML4 slot 320) with a 1 GiB ceiling (`0xFFFFA00040000000`).
* Maintains an intrusive frame ledger on metadata pages to ensure deterministic unmapping and frame release.
* Provides complete reverse-order rollback if partial mapping failure occurs during region expansion.


2. **Layer 2: Boundary-Tag Free-List Allocator (`KernelHeap`)**
* Intrusive 32-byte block headers (`HeapBlockHeader`) with 16-byte alignment guarantees.
* First-fit allocation policy with automatic block splitting when remaining capacity exceeds 48 bytes (`HEAP_MIN_BLOCK_SIZE`).
* Constant-time bidirectional coalescing using preceding block boundary tags (`prev_physical_size`) and forward header inspection.
* Safe deallocation with magic signature verification (`HEAP_BLOCK_ALLOC_MAGIC` / `HEAP_BLOCK_FREE_MAGIC`) and double-free detection.
* Self-tests covering zero-size, invalid alignment, capacity overflow, custom alignment padding, and coalescing.



### Public Interfaces

* `aryntra::memory::KernelHeap::instance().allocate(size, alignment)`
* `aryntra::memory::KernelHeap::instance().deallocate(ptr)`
* C-style convenience wrappers: `kmalloc(size)`, `kmalloc_aligned(size, alignment)`, `kfree(ptr)`

---

## Execution Architecture (MS-03.3)

```text
TaskControlBlock (TCB)
  - TaskId, TaskState (Created, Active, Terminating, Terminated)
  - Child Thread Ledger (1..N Threads per Task)
        |
        +---> ThreadControlBlock
                - ThreadId, Owner TaskId, ThreadState (Created, Ready, Running, Blocked, Terminated)
                - ThreadContext (160 bytes, 16-byte aligned, System V AMD64 ABI compliant)
                - KernelStack (16 KiB heap-allocated, 4 KiB aligned base, 16-byte aligned top)
                - Entry point & argument pointers

```
