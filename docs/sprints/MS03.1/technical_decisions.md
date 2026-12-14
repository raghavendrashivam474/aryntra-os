# Aryntra OS — MS-03.1 Technical Decisions
**Milestone:** MS-03.1 — Interrupt & Timer Infrastructure  
**Status:** Approved  

---

## TD-01: Milestone Renumbering & Documentation Reconciliation
### Context
`docs/architecture/OVERVIEW.md` previously listed `MS-02.5` as a planned milestone for hardware timers and interrupt routing. The active roadmap groups this milestone under the major version increment `MS-03.1`.
### Decision
Update `docs/architecture/OVERVIEW.md` to reference `MS-03.1` in place of the planned `MS-02.5` row. Preserve all historical completed milestone rows (`MS-00` through `MS-02.4`) and tags verbatim.

---

## TD-02: Local APIC Base Discovery & MMIO Mapping Window
### Context
The Local APIC registers are accessed via memory-mapped I/O (MMIO). The physical base address is specified in the `IA32_APIC_BASE` MSR (`0x1B`). Accessing MMIO requires uncacheable page attributes (`PCD` / `NO_CACHE`) to prevent CPU caching of memory-mapped device state.
### Decision
1. Read the Local APIC physical base from MSR `0x1B` (masking address bits `12..51`).
2. Map the physical page to a dedicated higher-half virtual address `0xFFFFFF7000000000` via `VirtualMemoryManager::map_page(..., PageFlags::WRITABLE | PageFlags::NO_CACHE)`.
3. Provide volatile 32-bit aligned register read/write primitives enforcing proper memory barriers.

---

## TD-03: Dual Dispatch Path (Exceptions vs. Hardware IRQs)
### Context
CPU exceptions (vectors 0–31) are currently terminal panics dispatched via `exception_dispatcher` (`[[noreturn]]`). Hardware interrupts (vectors 32–255) must execute registered C++ handlers, issue End-of-Interrupt (EOI) acknowledgements to the Local APIC, and return via `iretq`.
### Decision
1. Retain `exception_dispatcher` for vectors 0–31.
2. Introduce `irq_dispatcher` for vectors 32–255.
3. In `interrupt_stubs.asm`, route IRQ vectors to an `irq_common_stub` that preserves registers, calls `irq_dispatcher`, executes register restoration, and issues `iretq`.
