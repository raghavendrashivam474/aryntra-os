# MS-03.2 Known Limitations & Technical Debt Register

**Milestone:** MS-03.2 — Kernel Heap & Dynamic Memory Allocator  
**Status:** ACTIVE REGISTER  
**Date:** 2025-02-18

This document records architectural limitations, technical debt, and deferred requirements identified during Milestone MS-03.2.

---

## 1. Upstream Technical Debt (Inherited)

### DEBT-01: PMM Bitmap Sizing from `highest_address` (WP-07)
* **Location:** `kernel/memory/physical_memory.cpp:115-121`
* **Description:** The physical memory manager calculates bitmap byte capacity based on `highest_address / PAGE_SIZE / 8`, covering the entire physical address range up to the highest memory descriptor rather than only the sum of usable RAM spans.
* **Impact:** In sparse physical address maps with memory-mapped I/O or high device registers, the PMM bitmap allocates more management frames than strictly required for usable RAM.
* **Resolution Plan:** Tracked for remediation during future memory management optimization sprints (post MS-04).

### DEBT-02: VMM Intermediate Page Table Reclamation (WP-07)
* **Location:** `kernel/memory/virtual_memory.cpp:125-144` (`unmap_page`)
* **Description:** When virtual pages are unmapped via `unmap_page()`, the active Page Table Entry (PTE) is cleared and invalidated (`invlpg`), but parent paging tables (Page Tables, Page Directories, Page Directory Pointer Tables) are not inspected or freed if they become completely empty.
* **Impact:** Long-lived unmapping patterns leave empty intermediate paging structures allocated in physical memory.
* **Resolution Plan:** Implement reference-counted intermediate table tracking when process address space destruction is introduced in user-space milestones.

### DEBT-03: VMM `map_page` Partial-Failure Rollback
* **Location:** `kernel/memory/virtual_memory.cpp:88-120`
* **Description:** If `map_page()` allocates a new intermediate page directory/table from PMM and a subsequent level allocation or mapping step fails, the intermediate table frame is not freed and remains linked into the active page table tree.
* **Impact:** Benign under normal operation; causes minor frame leakage only during unrecoverable physical memory exhaustion.

---

## 2. Heap Subsystem Limitations (MS-03.2)

### LIMIT-01: Virtual Address Monotonic Advance on Region Release
* **Location:** `kernel/memory/kernel_heap.cpp:182-230` (`release_region`)
* **Description:** When an allocated `HeapRegion` is completely released back to the backing provider (pages unmapped and physical frames returned to PMM), `m_current_vaddr` is not rewound.
* **Impact:** The virtual address span formerly occupied by the released region is not immediately reused by subsequent `allocate_region()` calls. The allocator monotonically claims virtual address space up to `HEAP_VIRTUAL_CEILING` (1 GiB span = 262,144 4 KiB pages).
* **Mitigation:** In the current single-process early kernel, the 1 GiB reservation ceiling is more than sufficient. A virtual address span manager (VMA list or buddy tree) will be introduced in MS-04 when task virtual address spaces are implemented.

### LIMIT-02: Single-Core Concurrency & Non-Reentrancy Assumption
* **Location:** `kernel/memory/kernel_heap.cpp`
* **Description:** `KernelHeap` contains no internal spinlocks, mutexes, or interrupt-disable guards.
* **Invariants Enforced:**
1. The heap is initialized in early single-core boot prior to `sti`.
2. Hardware interrupt service routines (ISRs) and the APIC timer handler strictly obey the **zero-allocation rule** (no `kmalloc`/`kfree` within interrupt context).
* **Future Requirement:** Spinlock-protected heap operations or per-CPU slab allocators must be introduced prior to Symmetric Multiprocessing (SMP) bring-up.

### LIMIT-03: `PageFlags::NO_EXECUTE` Deferred
* **Location:** `kernel/memory/kernel_heap.cpp:115`
* **Description:** Heap backing pages are mapped with `PageFlags::WRITABLE` (`PRESENT` is implicitly added by `map_page`). `PageFlags::NO_EXECUTE` (bit 63) is not enabled.
* **Rationale:** Full validation of `EFER.NXE` (No-Execute Enable) bit across all bootloader handoff modes is scheduled for a dedicated security-hardening milestone.

### LIMIT-04: No Global C++ `new` / `delete` Overloads
* **Location:** `kernel/include/memory/kernel_heap.hpp`
* **Description:** Global `operator new` and `operator delete` are intentionally not declared or overridden in MS-03.2. Kernel code must explicitly call `aryntra::memory::kmalloc()` / `kfree()` or `KernelHeap::instance().allocate()` / `deallocate()`.
* **Rationale:** Prevents accidental implicit allocations in non-heap-ready compilation units or ISR contexts.
