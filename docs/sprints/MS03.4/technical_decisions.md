# Aryntra OS — MS-03.4 Technical Decisions: Kernel Stack Guard Pages & Dedicated Virtual Reservations

**Milestone:** MS-03.4 — Kernel Stack Guard Pages & VMM Hardening  
**Status:** Approved Architectural Specification (WP-01 & WP-02)  
**Date:** 2026-12-22  
**Baseline:** v-M-03.3 (`867338c`)

---

## 1. Architectural Problem & Objective

In MS-03.3, kernel thread execution stacks were allocated via `KernelHeap::kmalloc_aligned(size, 4096)`. While functionally sufficient for initial descriptor and context validation, this model has critical safety limitations:

1. **Contiguous Heap Backing:** The heap manages contiguous 2 MiB memory regions. A stack allocated on the heap sits directly adjacent to heap metadata (`HeapBlockHeader`), subsequent heap allocations, or free-list nodes.
2. **Absence of Guard Boundaries:** There is no unmapped virtual memory boundary below or above the stack. A downward stack overflow silently overwrites heap structures, causing delayed, untraceable corruption instead of a controlled, immediate hardware fault.
3. **Paging Coarseness:** Unmapping a 4 KiB guard page inside an active heap region would create virtual holes in the heap provider's contiguous virtual address range, corrupting the heap's block splitting, backward/forward coalescing, and page-accounting invariants.

**Engineering Objective:**
Establish an independent kernel stack memory subsystem where every stack:

- Possesses an explicitly owned, non-overlapping virtual address reservation.
- Has a mandatory unmapped 4 KiB guard page immediately below the lowest usable virtual address.
- Is backed by physical frames acquired directly from the Physical Memory Manager (PMM) and mapped via the Virtual Memory Manager (VMM).
- Replaces heap dependence with direct, verifiable physical and virtual lifecycle tracking.
- Converts stack overflow into an immediate, deterministically triaged `#PF` (Vector 14).

---

## 2. Architectural Comparison: Option A vs. Option B

| Architectural Dimension | Option A: Heap-Backed with Carved Guard Page | Option B: Dedicated PMM/VMM Stack Regions (Selected) |
| :--- | :--- | :--- |
| **Virtual Address Ownership** | Shared with dynamic heap (`0xFFFFA00000000000`) | Dedicated higher-half reservation (`0xFFFFB00000000000`) |
| **Guard Page Feasibility** | Unmapping a page inside a heap region violates heap contiguous-backing invariants | Naturally unmapped virtual page within reserved slot |
| **Physical Frame Ownership** | Indirect (owned by `HeapRegion` frame ledger) | Explicit (owned by `KernelStack` frame ledger) |
| **Fragmentation & Coalescing** | Heap suffers internal/external fragmentation from 16 KiB blocks | Zero heap fragmentation; dedicated slots have deterministic layout |
| **Failure Rollback** | Complex; rolling back partial heap states risks heap corruption | Simple; cleanly unmap mapped pages and release frames to PMM |
| **Exception Triage** | Difficult to differentiate heap corruption from guard page hits | Trivial; address range is dedicated and bounded |
| **Subsystem Decoupling** | High coupling: Execution subsystem depends on Heap subsystem | Low coupling: Execution stacks depend only on foundational PMM & VMM |

**Decision:** Option B is unconditionally selected. Stacks are removed from the heap allocator entirely and transitioned to dedicated PMM-backed, VMM-mapped stack regions with unmapped guard pages.

---

## 3. Virtual Address Space Reservation (WP-01)

### 3.1 Reservation Parameters

- **PML4 Index:** **352**
- **Canonical Virtual Base:** `0xFFFFB00000000000ULL`
- **Canonical Virtual Ceiling:** `0xFFFFB00010000000ULL` (256 MiB reservation window)
- **Non-Overlap Invariant:**
  - Limine HHDM: PML4 256 (`0xFFFF800000000000`)
  - VMM Test Mapping: PML4 288 (`0xFFFF900000000000`)
  - Kernel Dynamic Heap: PML4 320 (`0xFFFFA00000000000`)
  - Stack Region Window: PML4 352 (`0xFFFFB00000000000`) [THIS SUBSYSTEM]
  - Controlled PF Test: PML4 445 (`0xFFFFDEADBEEF0000`)
  - MMIO (APIC/IOAPIC): PML4 510 (`0xFFFFFFFF70000000`)
  - Kernel ELF & Boot Stack: PML4 511 (`0xFFFFFFFF80000000`)

### 3.2 Stack Slot Geometry

To guarantee bounded virtual memory management and deterministic indexing matching `MAX_REGISTRY_THREADS = 64`:

- **Slot Capacity:** 64 KiB (`0x10000` bytes, 16 pages) per stack slot.
- **Max Registered Slots:** 64 concurrent stack slots.
- **Total Active Footprint:** `64 * 64 KiB = 4 MiB` (fits within two 2 MiB Page Directories, requiring at most two 4 KiB PT page tables).

### 3.3 Stack Layout Within Slot

For slot index $i \in [0, 63]$:

`Slot Base = STACK_VIRTUAL_BASE + (i * 0x10000)`

```text
+-------------------------------------------------------------------------+
| Guard Page (Unmapped) | 4 KiB                                           |
| Address: [Slot Base, Slot Base + 0x1000) | PTE = 0 (Not Present)        |
+-------------------------------------------------------------------------+
| Usable Stack Region (Mapped, Writable) | 16 KiB default (4 pages)       |
| Address: [Slot Base + 0x1000, Slot Base + 0x1000 + usable_size)         |
| PTE = Phys | WRITABLE | PRESENT                                         |
+-------------------------------------------------------------------------+
| Unused Reserved Slot Cushion (Unmapped) | (60 KiB - usable_size)        |
| Address: [Slot Base + 0x1000 + usable_size, Slot Base + 0x10000)        |
| PTE = 0 (Not Present)                                                   |
+-------------------------------------------------------------------------+

```

* **Stack Base:** `Slot Base + 0x1000` (4 KiB page-aligned)
* **Stack Top:** `Slot Base + 0x1000 + usable_size` (16-byte aligned)
* **Initial RSP:** `Stack Top - 16`
* Stack grows **downward** from `Stack Top` toward `Stack Base`.
* If execution exceeds the usable stack capacity and pushes or writes below `Stack Base`, the CPU accesses `Guard Page` (`Slot Base + 0xFF8` or lower).
* Because `Guard Page` has no Present bit in the PT, CPU triggers `#PF` (Vector 14) with:
* `CR2 = Slot Base + offset`
* `Error Code bit 0 = 0` (Non-present page)
* `Error Code bit 1 = 1` (Write violation)



---

## 4. Resource Ownership Chain & Data Structures (WP-02)

### 4.1 Enhanced `KernelStack` Descriptor

```cpp
constexpr size_t DEFAULT_KERNEL_STACK_SIZE = 16384; // 16 KiB (4 pages)
constexpr size_t MINIMUM_KERNEL_STACK_SIZE = 4096;  // 4 KiB (1 page)
constexpr size_t MAXIMUM_KERNEL_STACK_SIZE = 61440; // 60 KiB (15 pages)
constexpr size_t STACK_SLOT_SIZE           = 65536; // 64 KiB (16 pages)
constexpr size_t MAX_STACK_PAGES           = MAXIMUM_KERNEL_STACK_SIZE / PAGE_SIZE; // 15
constexpr uint32_t INVALID_STACK_SLOT      = 0xFFFFFFFF;

struct KernelStack {
    void*    base{nullptr};       // Lowest virtual address of usable stack
    size_t   size{0};             // Usable byte capacity
    void*    top{nullptr};        // Highest virtual address (usable stack top, RSP start)
    void*    guard_page{nullptr}; // Virtual address of 4 KiB unmapped guard page
    uint32_t slot_index{INVALID_STACK_SLOT};
    bool     owned{false};

    // Explicit physical frame ledger for safe release and rollback
    uint64_t frames[MAX_STACK_PAGES]{0};
    size_t   frame_count{0};

    bool is_valid() const;
    void reset();
};

```

### 4.2 Explicit Ownership Hierarchy

```text
ThreadControlBlock
       │
       └── owns KernelStack
                 │
                 ├── owns Virtual Slot Index [0..63]
                 │         │
                 │         ├── Guard Page Virtual Address (Unmapped)
                 │         └── Usable Virtual Range [base, top)
                 │
                 └── owns Physical Frame Ledger: frames[0..frame_count-1]
                           (Explicitly released to PMM upon teardown)

```

---

## 5. Transactional Allocation & Teardown Protocol

### 5.1 Allocation Algorithm (`allocate_kernel_stack`)

1. **Validation:** Check requested usable size ($\ge 4096$, $\le 61440$, aligned to 16 bytes).
2. **Slot Acquisition:** Locate free slot $i \in [0, \text{MAX\_STACK\_SLOTS} - 1]$ from static slot bitmap/ledger. If none available, fail cleanly.
3. **Address Calculation:**
* `guard_page = STACK_VIRTUAL_BASE + (i * STACK_SLOT_SIZE)`
* `usable_base = guard_page + PAGE_SIZE`
* `usable_top = usable_base + usable_size`


4. **Physical Frame Acquisition & Mapping (Atomic Loop):**
For page $j \in [0, (\text{usable\_size} / 4096) - 1]$:
* `uint64_t page_vaddr = usable_base + (j * PAGE_SIZE)`
* Allocate physical frame `phys_frame` from PMM.
* If PMM allocation fails: **ROLLBACK** (goto step 5).
* Map `vmm.map_page(page_vaddr, phys_frame, PageFlags::WRITABLE)`.
* If VMM mapping fails: release `phys_frame` to PMM, **ROLLBACK** (goto step 5).
* Store `phys_frame` in `stack.frames[j]`.
* Increment `stack.frame_count`.


5. **Rollback Handler (On Failure):**
For each frame successfully mapped in reverse ($k = \text{frame\_count} - 1 \dots 0$):
* `vmm.unmap_page(usable_base + (k * PAGE_SIZE))`
* `pmm.release_frame(stack.frames[k])`
* Release slot $i$ back to the free slot pool.
* Zero stack metadata and return `false`.


6. **Commit:**
* `stack.base = usable_base`
* `stack.size = usable_size`
* `stack.top = usable_top`
* `stack.guard_page = guard_page`
* `stack.slot_index = i`
* `stack.owned = true`
* Return `true`.



### 5.2 Destruction Algorithm (`free_kernel_stack`)

1. Validate `stack.owned` and `stack.slot_index != INVALID_STACK_SLOT`.
2. For each mapped page $k \in [0, \text{stack.frame\_count} - 1]$:
* `uint64_t page_vaddr = reinterpret_cast<uint64_t>(stack.base) + (k * PAGE_SIZE)`
* `vmm.unmap_page(page_vaddr)` (clears PTE, executes `invlpg`)
* `pmm.release_frame(stack.frames[k])` (returns physical frame to PMM pool)


3. Return slot index `stack.slot_index` to free pool.
4. Call `stack.reset()`. Return `true`.

---

## 6. Page-Table Reclamation Debt Assessment (WP-03 Context)

`MS-03.2` recorded that `VirtualMemoryManager::unmap_page()` does not reclaim empty intermediate page tables (PT frames).

* **Audit Finding:** Because all 64 kernel stack slots are clustered in a contiguous 4 MiB virtual space (`0xFFFFB00000000000–0xFFFFB00000400000`), the entire stack subsystem touches at most one PML4 entry, one PDPT entry, two Page Directory entries, and two Page Table frames (total: 4 pages = 16 KiB of page table infrastructure).
* **Conclusion:** These two PT frames are permanently allocated on the first stack creation and safely reused across all future thread creation and destruction cycles. They never leak memory across repeated cycles. Attempting to add recursive page table pruning in this milestone would introduce unnecessary risk to active mappings without any measurable memory savings. The existing VMM non-reclamation contract is retained and documented as known debt.