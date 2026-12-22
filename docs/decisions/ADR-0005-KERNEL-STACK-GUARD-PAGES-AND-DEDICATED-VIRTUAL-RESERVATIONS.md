# ADR-0005: Kernel Stack Guard Pages & Dedicated Virtual Reservations

- **Status:** Accepted
- **Date:** 2026-12-22
- **Milestone:** MS-03.4
- **Author:** Aryntra OS Core Architecture Team

---

## Context
In MS-03.3, kernel execution stacks were allocated dynamically through `KernelHeap::kmalloc_aligned()`. While this allowed the initial execution registry and task/thread lifecycle infrastructure to be established, it introduced a significant memory safety hazard:
1. **Adjacent Heap Corruption:** The dynamic heap operates over contiguous 2 MiB virtual regions. A stack allocated on the heap directly neighbors other heap blocks or metadata.
2. **Absence of Guard Pages:** In the event of a downward stack overflow, the execution pointer writes into adjacent heap structures instead of causing an immediate hardware fault, resulting in silent, delayed memory corruption.
3. **Incompatibility with Coalescing:** Carving out an unmapped 4 KiB guard page inside an active heap region would puncture holes in the heap provider's contiguous address space, breaking block coalescing and free-list traversal invariants.

A robust kernel execution environment requires that every kernel execution stack have an isolated, explicitly owned virtual-memory reservation, direct physical backing from the Physical Memory Manager (PMM), and an unmapped 4 KiB guard page at its lower boundary that converts stack overflow into an immediate, detectable Page Fault (`#PF`, Vector 14).

---

## Decision

1. **Decouple Stacks from the Kernel Heap:**
   - Terminate all dynamic kernel stack allocation via `KernelHeap::kmalloc_aligned()`.
   - Implement an independent, guard-page-aware kernel stack region manager that interacts directly with the PMM for frame allocation and the VMM for page mapping.

2. **Dedicated Virtual Address Space Reservation:**
   - Reserve canonical higher-half virtual address space at **PML4 Index 352**:
     - Base: `0xFFFFB00000000000ULL`
     - Ceiling: `0xFFFFB00010000000ULL` (256 MiB reservation ceiling)
   - This range does not collide with Limine HHDM (PML4 256), VMM test mappings (PML4 288), Kernel Heap (PML4 320), Controlled `#PF` test (PML4 445), MMIO (PML4 510), or the Kernel ELF / Boot Stack (PML4 511).

3. **Deterministic Stack Slot Geometry:**
   - Partition the reservation into 64 KiB (`0x10000` bytes, 16 pages) slots, matching `MAX_REGISTRY_THREADS = 64`.
   - Each slot is structured as:
     - **Offset `0x0000` – `0x0FFF` (4 KiB):** Guard Page. Always unmapped (`PTE = 0`).
     - **Offset `0x1000` – `0x1000 + usable_size`:** Usable Stack. Backed by 4 KiB PMM physical frames and mapped with `PageFlags::WRITABLE | PageFlags::PRESENT`.
     - **Offset `0x1000 + usable_size` – `0xFFFF`:** Unused slot cushion. Unmapped (`PTE = 0`).
   - Default usable stack size remains 16 KiB (4 pages), with stack base page-aligned and stack top 16-byte aligned for the System V x86-64 ABI.

4. **Explicit Physical Frame Ownership & Rollback:**
   - `KernelStack` maintains an explicit physical frame ledger (`frames[]`).
   - Stack allocation is strictly transactional: if any frame allocation or VMM mapping fails midway, all previously mapped pages are unmapped, their physical frames are released to the PMM, and the slot is returned to the free pool.
   - Deallocation unmaps usable pages, issues `invlpg`, releases physical frames to the PMM, and recycles the slot.

5. **Page Fault Triage & Zero-Allocation Invariant:**
   - Exception vector 14 (`#PF`) inspects CR2 against registered stack guard boundaries.
   - If CR2 matches a guard page, the fault is classified as `[FAULT] TYPE=KERNEL_STACK_GUARD` and reported with the associated thread ID.
   - Fault triage is static, bounded, and strictly allocation-free.

6. **Page-Table Reclamation Policy:**
   - VMM retains intermediate page table frames (`PT`) upon page unmapping.
   - Because all 64 stack slots reside within a compact 4 MiB range (`0xFFFFB00000000000`–`0xFFFFB00000400000`), intermediate page-table overhead is permanently bounded to at most two PT frames (8 KiB) that are safely reused across all subsequent allocations. Recursive page-table reclamation is deferred as documented debt.

---

## Alternatives Considered

- **Option A: Heap-Backed Allocation with Hole Punching:** Carve out an unmapped 4 KiB guard page within a heap allocation. Rejected because it punches holes into contiguous heap regions, breaking boundary-tag coalescing and introducing heap metadata corruption risks.
- **Option B: Dedicated Virtual Window with Direct PMM Backing (Selected):** Direct reservation, clear ownership, unmapped virtual slots, zero heap impact, and clean transactional rollback.
- **Option C: Demand-Paged Stacks:** Leave all stack pages unmapped and fault them in on-demand. Rejected as out of scope for early fixed-size kernel stacks and excessively complex for early interrupt/exception paths.

---

## Consequences

### Positive
- Stack overflows immediately trigger a hardware Page Fault rather than corrupting adjacent memory.
- Dynamic heap allocator is completely decoupled from execution stack lifecycles.
- Explicit frame ledger guarantees that physical memory is never leaked or double-freed.
- Transactional allocation ensures clean rollback on resource exhaustion.
- Exception handling remains allocation-free and deterministic.

### Negative / Trade-offs
- Intermediate page table frames for the stack region are retained once allocated (bounded to $\le 8$ KiB).
- Maximum concurrent kernel stacks are bounded to 64 slots in the early kernel (matching `MAX_REGISTRY_THREADS`).

---

## Implementation Impact
- `kernel/include/execution/stack.hpp` & `kernel/execution/stack.cpp`: Implement dedicated stack region manager and frame ledger.
- `kernel/arch/x86_64/interrupts.cpp`: Add guard-page identification in Page Fault handler.
- `kernel/execution/registry.cpp`: Verify transactional integration with `ExecutionRegistry`.
- `tools/build.py`: Retain all existing verification targets and integrate stack guard verification.

---

## References
- ADR-0004: Kernel Heap and Dynamic Allocator Architecture
- MS-03.3: Task & Thread Foundation Sprint Documentation
- MS-03.4 Engineering Implementation Brief
