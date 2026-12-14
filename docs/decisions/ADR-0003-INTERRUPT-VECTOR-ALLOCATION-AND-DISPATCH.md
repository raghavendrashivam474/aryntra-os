# ADR-0003: Interrupt Vector Allocation, MMIO Mapping, and IRQ Dispatch Architecture

## Status
Accepted

## Context
Aryntra OS completed CPU descriptor tables and exception triage in MS-02.4. However, external hardware interrupts remained masked (`cli`). To support the Local APIC, I/O APIC, and hardware timer, the kernel requires:
1. An unambiguous interrupt vector allocation table that does not conflict with architectural exceptions (vectors 0–31).
2. A deterministic virtual memory mapping strategy for interrupt controller MMIO regions with cache-disable attributes.
3. A clean separation between non-returning exception handlers and returning hardware IRQ handlers.

## Decision
1. **Vector Allocation Scheme:**
   - `0x00`–`0x1F` (0–31): Reserved for CPU architectural exceptions.
   - `0x20`–`0x2F` (32–47): Standard hardware IRQs (ISA / I/O APIC lines 0–15).
   - `0x30` (48): Dedicated Local APIC Timer vector.
   - `0x31`–`0xFE` (49–254): Dynamic / driver IRQ vector pool.
   - `0xFF` (255): Local APIC Spurious Interrupt vector.

2. **MMIO Virtual Mapping:**
   - Dedicated MMIO Virtual Base: `0xFFFFFF7000000000`.
   - LAPIC Virtual Address: `0xFFFFFF7000000000` (mapped to physical base from MSR `0x1B`, typically `0xFEE00000`).
   - IOAPIC Virtual Address: `0xFFFFFF7000001000` (mapped to default physical base `0xFEC00000`).
   - Mapped with flags: `PageFlags::PRESENT | PageFlags::WRITABLE | PageFlags::NO_CACHE`.

3. **Assembly Bridge & Dispatch Contract:**
   - Exception vectors (0–31) continue to route via `isr_stub_table` to `exception_dispatcher`.
   - Hardware IRQ vectors (32–255) route via `irq_stub_table` to `irq_common_stub` -> `irq_dispatcher`.
   - `irq_dispatcher` invokes registered C++ handler callbacks, writes `0` to LAPIC EOI register (`0x0B0`) for valid vectors (excluding spurious vector `0xFF`), and returns to assembly for register restoration and `iretq`.

4. **Safety & Concurrency:**
   - IDT gates are configured as 64-bit Interrupt Gates (`0x8E`), ensuring `RFLAGS.IF` is automatically cleared on handler entry and restored on `iretq`.

## Consequences
- Zero breaking changes to MS-02.4 exception triage or `#PF` diagnostic infrastructure.
- Zero breaking changes to the `BootInfo` contract.
- Uncacheable MMIO register access prevents stale CPU cache hazards on APIC reads and writes.
