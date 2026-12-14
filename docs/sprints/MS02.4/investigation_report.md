# Aryntra OS — MS-02.4 Technical Investigation Report

**Milestone:** MS-02.4 — CPU Descriptors & Exception Handling  
**Target Architecture:** x86-64  
**Baseline Git Tag:** `v-M-02.3` (commit `1a3a398`)  
**Implementation Branch:** `feat/ms02-4-cpu-descriptors-exceptions`  
**Status:** Completed Investigation  

---

## 1. Executive Summary

MS-02.4 establishes Aryntra's owned x86-64 CPU descriptor tables (GDT, TSS) and exception-handling infrastructure (IDT, normalized assembly stubs, and C++ diagnostic dispatcher). Prior to this milestone, the kernel relied on the temporary GDT configured by Limine, ran with interrupts masked (`cli`), and had no active IDT. Any processor fault would trigger an unhandled double-fault and triple-fault CPU shutdown.

This investigation analyzes the existing entry stack, linker sections, active paging state, serial diagnostics, panic mechanisms, and build orchestration to ensure our descriptor tables and exception infrastructure integrate seamlessly without destabilizing existing boot or memory subsystems.

---

## 2. Baseline Architecture & Subsystem Inspection

### 2.1 Boot & Stack Baseline (`boot/entry.asm`, `scripts/linker/kernel.ld`)

* **Kernel Virtual Base:** `0xFFFFFFFF80000000` (higher-half negative 2 GiB).
* **Existing Kernel Stack:** Declared in `boot/entry.asm` in `section .bss` with 16-byte alignment:
  * **Bottom symbol:** `kernel_boot_stack_bottom`
  * **Top symbol:** `kernel_boot_stack_top`
  * **Capacity:** 64 KiB (`resb 65536`).
* **RSP0 Linkage:** The existing `kernel_boot_stack_top` symbol will be referenced via `extern "C"` to populate TSS `RSP0`. No duplicate kernel execution stack will be created.
* **Linker Section Placement:** `.bss` is allocated within the read-write `data` PT_LOAD segment (`kernel.ld:42–46`). All static descriptor arrays (GDT, TSS, IDT) and dedicated double-fault stacks placed in `.bss` are mapped and writable prior to kernel entry.
* **CPU Long-Mode State:** Entered via Limine in 64-bit long mode (`cli`, `cld`, `CR0.EM=0`, `CR0.MP=1`, `CR4.OSFXSR=1`, `CR4.OSXMMEXCPT=1`). Interrupts remain disabled (`cli`).

### 2.2 Memory Subsystem Baseline (`kernel/memory/virtual_memory.cpp`, `physical_memory.cpp`)

* **Paging Model:** 4-level x86-64 paging active via bootloader `CR3`.
* **HHDM Physical Translation:** Available at `boot_info.hhdm_offset` (`0xFFFF800000000000`).
* **Translation API:** `VirtualMemoryManager::translate(vaddr, phys)` is available and `const`-safe. It walks `PML4 -> PDPT -> PD -> PT` to verify page mappings.
* **Invariant:** MS-02.4 descriptor tables and IST stacks must reside in mapped kernel virtual memory. They will not alter `CR3` or modify active paging structures.
* **Self-Test Collision Avoidance:** VMM self-test allocates and maps `0xFFFF900000000000ULL`. The MS-02.4 controlled page-fault verification will use test address `0xFFFFDEADBEEF0000ULL` to guarantee zero interference.

### 2.3 Diagnostic & Panic Baseline (`kernel/serial.cpp`, `kernel/panic.cpp`)

* **Serial Driver:** Pure polling port I/O over COM1 (`0x3F8`). Lockless, heapless, non-blocking. Safe to call from any exception context (including Double Fault).
* **Panic Contract:** `panic(stage, reason)` outputs formatted diagnostics over COM1 and calls `aryntra_arch_halt()` (`cli; hlt` loop).
* **Fatal Exception Policy:** Exception dispatcher will format register dump and `CR2` diagnostics, then invoke `panic("EXCEPTION", ...)` or `halt_safe()` directly.

### 2.4 Build & Verification Harness (`tools/build.py`)

* **Compiler Flags:** `clang++ --target=x86_64-unknown-none-elf -std=c++20 -ffreestanding -fno-builtin -fno-exceptions -fno-rtti -mno-red-zone -fno-stack-protector -mcmodel=kernel -mgeneral-regs-only -Wall -Wextra`
* **Assembler Flags:** `nasm -f elf64`
* **Linker Flags:** `ld.lld -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -T scripts/linker/kernel.ld`
* **Source Discovery:** Explicit file arrays in `build_kernel_objects()`. All new `.cpp` and `.asm` files must be registered explicitly in `tools/build.py`.
* **Verification Markers:** Dual BIOS (`boot-verify`) and UEFI (`uefi-verify`) harnesses match identical required serial string lists.

---

## 3. Structural Design & Contracts

### 3.1 GDT Structure & Selectors

* **Slot 0 (`0x00`):** Null descriptor (`0x0`).
* **Slot 1 (`0x08`):** Kernel 64-bit Code Segment (`0x00AF9A000000FFFF` — Base `0`, Limit `0xFFFFF`, `G=1`, `L=1`, `P=1`, `DPL=0`, Type `0xA` Execute/Read).
* **Slot 2 (`0x10`):** Kernel 64-bit Data Segment (`0x00CF92000000FFFF` — Base `0`, Limit `0xFFFFF`, `G=1`, `DB=1`, `P=1`, `DPL=0`, Type `0x2` Read/Write).
* **Slots 3–4 (`0x18`):** 64-bit TSS Descriptor (16 bytes, occupying 2 consecutive 8-byte slots — Base = address of `g_tss`, Limit = `sizeof(TSS) - 1`, Type `0x9` 64-bit TSS Available, `P=1`, `DPL=0`).
* **GDTR:** 10-byte packed structure (`limit` = `39`, `base` = address of `g_gdt`).
* **Segment Reloading:** `CS` reloaded via far return (`push 0x08; lea rax, [rel .reload_cs]; push rax; retfq`). `DS`, `ES`, `SS` reloaded with `0x10`. `FS`, `GS` cleared to `0`.

### 3.2 Task State Segment (TSS) & Dedicated Double-Fault Stack

* **TSS Size:** 104 bytes packed (verified via `static_assert(sizeof(TSS) == 104)`).
* **RSP0:** Initialized to `&kernel_boot_stack_top`.
* **Dedicated Double-Fault Stack:** 16 KiB static `.bss` array (`alignas(16) uint8_t g_double_fault_stack[16384]`).
* **IST1:** Initialized to the top of `g_double_fault_stack`.
* **I/O Map Base:** Set to `104` (`sizeof(TSS)`), disabling I/O bitmap.
* **LTR:** Task Register loaded with TSS selector `0x18` via `ltr`.

### 3.3 Interrupt Descriptor Table (IDT)

* **Table Size:** 256 gates $\times$ 16 bytes = 4096 bytes (1 page).
* **Gate Layout (16 bytes packed):**
  * `offset_low` (`uint16_t`, bits `0..15`)
  * `selector` (`uint16_t`, `0x08`)
  * `ist` (`uint8_t`, bits `0..2` = IST index, bits `3..7` = `0`)
  * `type_attributes` (`uint8_t`, `0x8E` = Present, DPL 0, 64-bit Interrupt Gate)
  * `offset_middle` (`uint16_t`, bits `16..31`)
  * `offset_high` (`uint32_t`, bits `32..63`)
  * `reserved` (`uint32_t`, `0`)
* **Gate Allocation:**
  * **Vectors 0–31:** Individual exception entry stubs (`isr_stub_0` .. `isr_stub_31`).
  * **Vector 8 (Double Fault):** Assigned `ist = 1` (IST1).
  * **Vectors 32–255:** Default unexpected interrupt stub (`isr_stub_default`).
* **IDTR:** 10-byte packed structure (`limit` = `4095`, `base` = address of `g_idt`). Loaded via `lidt`.

### 3.4 Assembly Stub & Stack Frame Contract

System V AMD64 ABI requires `(RSP + 8) % 16 == 0` upon function entry.

```text
Hardware push on exception:
  [RSP + 32] SS
  [RSP + 24] RSP
  [RSP + 16] RFLAGS
  [RSP + 8]  CS
  [RSP + 0]  RIP

If no error code pushed by CPU:
  Stub pushes dummy error code (0)
  Stub pushes vector number (0..31)

Common stub pushes 15 GPRs:
  RAX, RBX, RCX, RDX, RSI, RDI, RBP, R8, R9, R10, R11, R12, R13, R14, R15

Total pushed bytes:
  Hardware (40) + ErrCode (8) + Vector (8) + 15 * GPRs (120) = 176 bytes.
  176 % 16 == 0.

When `call exception_dispatcher` executes, it pushes an 8-byte return address:
  (176 + 8) % 16 == 8 -> exactly ABI compliant!

```

`mov rdi, rsp` passes `ExceptionFrame*` as the 1st argument to C++.

---

## 4. Proposed Source File Organization

```text
kernel/
├── arch/
│   └── x86_64/
│       ├── gdt.cpp
│       ├── tss.cpp
│       ├── idt.cpp
│       ├── interrupts.cpp
│       └── interrupt_stubs.asm
└── include/
    └── arch/
        └── x86_64/
            ├── gdt.hpp
            ├── tss.hpp
            ├── idt.hpp
            ├── interrupts.hpp
            └── exception_frame.hpp

```

---

## 5. Incompatibilities & Architectural Risk Assessment

1. **Zero Breaking Changes:** Bootloader handoff, PMM, VMM, and Rust runtime ABI remain completely untouched.
2. **Deterministic IST Execution:** Vector 8 (`#DF`) executes on a dedicated, mapped 16 KiB stack, preventing stack overflow from cascading into an immediate triple fault.
3. **No Dynamic Allocations:** Descriptors, stacks, and exception stubs use static kernel storage.