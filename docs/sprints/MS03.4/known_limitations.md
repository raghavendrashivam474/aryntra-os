# MS-03.4 Known Limitations & Technical Debt Register

**Milestone:** MS-03.4 — Kernel Stack Guard Pages & VMM Hardening  
**Status:** ACTIVE REGISTER  
**Date:** 2026-12-22  

---

## 1. Inherited Technical Debt & Limitations

* **DEBT-01 (PMM Bitmap Sizing):** Bitmap covers up to `highest_address`; optimization deferred post MS-04.
* **DEBT-02 (VMM Intermediate Page Table Reclamation):** Empty intermediate page directories/tables are not freed upon `unmap_page()`. For the 64 stack slots in the 4 MiB stack window, intermediate PT overhead is strictly bounded to $\le 2$ PT frames (8 KiB) reused across all cycles.
* **DEBT-03 (VMM Rollback):** `map_page()` intermediate directory allocations are retained in paging structures.
* **LIMIT-01 (Heap Monotonic VAddr):** Heap virtual ceiling (1 GiB) advances monotonically on region allocation.
* **LIMIT-02 (Single-Core Non-Reentrancy):** Single-core execution assumption; zero-allocation ISR invariant enforced.
* **LIMIT-03 (`NO_EXECUTE` Bit Deferred):** Heap and stack pages mapped without NX bit until `EFER.NXE` validation milestone.
* **LIMIT-04 (No Global C++ `new`/`delete`):** Explicit allocator methods and C wrappers used exclusively.
* **LIMIT-05 (Absence of Scheduler & Dispatch Mechanism):** CPU context switching and preemption deferred to MS-04.

---

## 2. MS-03.4 Specific Limitations & Architectural Boundaries

### LIMIT-07: Static Stack Slot Window Capacity
* **Description:** The kernel stack virtual window (PML4 352: `0xFFFFB00000000000`) is configured with a static capacity of `MAX_STACK_SLOTS = 64` slots (4 MiB total virtual span).
* **Impact:** A maximum of 64 concurrent dynamically allocated execution stacks can exist simultaneously. Attempting to allocate a 65th concurrent stack returns an allocation failure and is handled via transactional rollback.
* **Resolution Plan:** Dynamic multi-PDPT stack window expansion will be introduced when multi-tasking scale requires $> 64$ threads (MS-04).

### LIMIT-08: Fixed Stack Guard Geometry (Lower Guard Page Only)
* **Description:** Each 64 KiB stack slot implements an unmapped 4 KiB guard page at the lower boundary (lowest virtual address) to catch downward stack growth overflows. An upper guard page above the stack top is not explicitly carved since kernel stacks grow strictly downward (RSP decrement).
* **Impact:** Out-of-bounds upward accesses from the stack top into the unmapped slot cushion will fault as non-present pages, but are treated as standard non-present faults rather than dedicated stack guard violations.
* **Resolution Plan:** Dual upper/lower guard page enforcement will be added when user-space thread stacks with bidirectional buffers are introduced.

### LIMIT-09: Single-Fault Exception Frame Diagnostic
* **Description:** When a stack guard violation triggers #PF on Vector 14, the kernel triages the fault, attributes it to the thread/slot, prints diagnostic state, and executes a deterministic safe panic halt. Thread recovery/termination without kernel panic is deferred until per-thread fault recovery policies are designed.
* **Impact:** Any kernel stack overflow halts the system to prevent memory corruption.
* **Resolution Plan:** Kernel panic is the intended microkernel behavior for supervisor stack overflows; user-space stack faults will deliver thread termination signals in MS-05.