# Aryntra OS — MS-03.1 Investigation & Baseline Architecture Audit
**Milestone:** MS-03.1 — Interrupt & Timer Infrastructure  
**Baseline:** MS-02.4 (`v-M-02.4` @ `1159bd48e7ecb17494dc1d90212b0f427cf58c6c`)  
**Status:** Approved & Stage 0 Complete  

---

## 1. Executive Summary & Baseline Validation
Prior to introducing any hardware interrupt controller code, the full MS-02.4 build and automated test suite was executed against both BIOS (SeaBIOS) and UEFI (OVMF) targets in QEMU. The regression test suite passed with exit code 0, confirming:
1. Normal higher-half kernel entry and `BootInfo` validation.
2. PMM bitmap allocator self-tests (allocation, release, integrity).
3. VMM 4-level paging and higher-half mapping translation self-tests.
4. GDT, TSS (IST1 double-fault stack), and IDT initialization (gates 0–31 exception triage, 32–255 default panic).
5. Controlled `#PF` exception triage verification (`CR2`, error code decoding, register dump, deterministic halt).

---

## 2. Architecture Audit & Contract Inventory

### 2.1 Exception Stack Frame & Assembly ABI
- `ExceptionFrame` (`kernel/include/arch/x86_64/exception_frame.hpp`) is exactly 176 bytes packed.
- `interrupt_stubs.asm` preserves all 15 GPRs, clears `DF`, aligns the stack to 16 bytes, and passes `RSP` in `RDI` to `exception_dispatcher`.
- `exception_dispatcher` is marked `[[noreturn]]` and terminates via `panic()`.
- **Finding:** External hardware interrupts (IRQs) must return safely to the interrupted context (`iretq`). Hardware IRQs will use a dedicated assembly stub table and a separate returning C++ dispatcher (`irq_dispatcher`), reusing the identical 176-byte `ExceptionFrame` layout without altering existing exception handlers.

### 2.2 Memory Management & MMIO Mapping Support
- `VirtualMemoryManager::map_page(vaddr, paddr, flags)` (`kernel/memory/virtual_memory.cpp`) accepts standard x86-64 page flags and handles dynamic page-table allocation via PMM.
- `PageFlags::NO_CACHE` (`1ULL << 4`, Page Cache Disable / PCD) and `PageFlags::WRITABLE` (`1ULL << 1`) are already defined in `kernel/include/memory/memory_types.hpp`.
- **Finding:** The Local APIC and I/O APIC physical MMIO frames can be safely mapped to dedicated higher-half virtual addresses (`0xFFFFFF7000000000` window) with `PRESENT | WRITABLE | NO_CACHE` without modifying VMM internals.

### 2.3 Bootloader Contract & APIC Discovery Strategy
- `BootInfo` (`kernel/include/boot_info.hpp`) and `boot/handoff.cpp` normalize Limine memory maps, HHDM, and stack top. ACPI RSDP is not part of `BootInfo`.
- **Finding:** Local APIC does not require ACPI; its physical base is discovered directly from MSR `0x1B` (`IA32_APIC_BASE`, default `0xFEE00000`) and validated via `CPUID.01H:EDX.APIC[bit 9]`. The LAPIC Timer is an internal LVT source routed directly through the Local APIC. Standard I/O APIC base `0xFEC00000` is used for external routing. The protected `BootInfo` contract remains untouched.

### 2.4 Interrupt Vector Allocation
- Vectors `0`–`31`: Architectural CPU Exceptions (Reserved, non-returning).
- Vectors `32`–`47` (`0x20`–`0x2F`): External Hardware IRQs (ISA / I/O APIC).
- Vector `48` (`0x30`): Dedicated Local APIC Timer Vector.
- Vector `255` (`0xFF`): Local APIC Spurious Interrupt Vector.
- Vectors `49`–`254`: Unassigned / Reserved (Handled by safe default stub).

---

## 3. Discrepancy Reconciliation
`docs/architecture/OVERVIEW.md` listed planned milestone `MS-02.5 — Hardware Timers & Interrupt Routing`. In accordance with project governance and release planning, this scope is formally established as **MS-03.1 — Interrupt & Timer Infrastructure**. Historical milestone tags `v-M-00` through `v-M-02.4` remain unchanged.
