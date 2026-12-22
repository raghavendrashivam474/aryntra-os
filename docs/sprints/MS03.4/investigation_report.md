# Aryntra OS — MS-03.4 Investigation Report
**Milestone:** MS-03.4 — Kernel Stack Guard Pages & VMM Hardening  
**Baseline Commit:** `867338cf1c2c5aeb0ece5f0fcd79fa7e55766a53` (v-M-03.3)  
**Branch:** `feature/ms-03.4-stack-guard-pages`  
**Date:** 2026-12-22  
**Status:** WP-00 Completed  

---

## 1. Baseline Audit & Pre-Implementation Verification

### 1.1 Git Working Tree & Tag Verification
Prior to beginning any implementation, the repository state was audited:
- Current branch at baseline: `main`
- Commit: `867338c` (`Merge pull request #10 from raghavendrashivam474/feature/ms-03.3-task-thread-foundation`)
- Exact matching tag: `v-M-03.3`
- Working tree status: clean (`git status --short` returned 0 lines)

### 1.2 Full Verification Suite Execution
All four automated verification targets in `tools/build.py` were executed on the clean baseline. Each target completed with exit code `0` and demonstrated all required runtime serial markers:

| Target | Exit Code | Duration | Captured Serial Highlights / Validation Status |
|---|---|---|---|
| `all` | 0 | 39.32s | Prototype ELF verified; Kernel ELF verified; BIOS boot passed; UEFI/OVMF boot passed; Controlled `#PF` triage verified |
| `boot-verify` | 0 | 15.45s | BIOS boot, PMM tests, VMM tests, Heap tests, APIC/Timer ticks (1-4), ExecMgr self-tests (Task, Thread, Alignment, Transitions, Rollback, Stress) passed |
| `uefi-verify` | 0 | 8.33s | OVMF UEFI boot, identical subsystem validation sequence passed |
| `exception-verify` | 0 | 7.37s | Controlled `#PF` triggered at `0xFFFFDEADBEEF0000`, CR2 captured, non-present write decoded, architectural registers dumped, deterministic halt |

Full raw verification logs have been preserved in `docs/sprints/MS03.4/` (`baseline_verify_all.txt`, `baseline_verify_boot_verify.txt`, `baseline_verify_uefi_verify.txt`, `baseline_verify_exception_verify.txt`, and `baseline_summary.csv`).

---

## 2. Subsystem Contract Audit

### 2.1 Physical Memory Manager (PMM)
- **Source:** `kernel/include/memory/physical_memory.hpp`, `kernel/memory/physical_memory.cpp`
- **Allocation Granularity:** 4 KiB (`PAGE_SIZE = 4096`).
- **Policy:** Default-deny bitmap allocator. All physical memory starts marked as allocated (1); usable memory from Limine memory map is marked free (0). Protected zones (IVT 0x0–0x1000, PMM bitmap frames, Kernel ELF segments, Boot Stack) are explicitly preserved.
- **Operations:**
  - `allocate_frame(uint64_t& physical_address)`: linear search from `m_last_search_frame`, sets bit, decrements `m_free_frames`, increments `m_allocated_frames`, returns 4 KiB page-aligned physical address.
  - `release_frame(uint64_t physical_address)`: checks 4 KiB page alignment, checks bounds, rejects double-free if frame bit is already 0, clears bit, decrements `m_allocated_frames`, increments `m_free_frames`.
  - `phys_to_virt()` / `virt_to_phys()`: direct translation via bootloader HHDM offset (`0xFFFF800000000000`).
- **Invariants & Safety Rules:**
  - Frame allocation is strictly page-aligned.
  - Releasing an unaligned address returns `false` safely without corrupting bitmap state.
  - A physical frame must never be released while an active virtual page table entry points to it.

### 2.2 Virtual Memory Manager (VMM)
- **Source:** `kernel/include/memory/virtual_memory.hpp`, `kernel/memory/virtual_memory.cpp`
- **Paging Architecture:** Standard x86-64 4-Level Paging (PML4 -> PDPT -> PD -> PT -> 4 KiB Physical Frame).
- **CR3 & Hierarchy:** Inherits active page tables configured by Limine bootloader, accessing physical page tables through the HHDM.
- **Operations:**
  - `translate(uint64_t vaddr, uint64_t& paddr)`: Canonical check (`is_canonical`), 4-level walk, checks huge-page flags (1 GiB in PDPT, 2 MiB in PD), returns physical address + offset. Returns `false` if unmapped or non-canonical.
  - `map_page(uint64_t vaddr, uint64_t paddr, uint64_t flags)`: Validates canonical address and 4 KiB alignment of both virtual and physical addresses. Creates missing PDPT, PD, and PT frames on-demand by allocating physical frames from PMM and zeroing them. Validates that the target PT entry is not already present (prevents silent overwrites). Sets `(paddr & ~0xFFF) | flags | PRESENT`, and issues `invlpg(vaddr)`.
  - `unmap_page(uint64_t vaddr)`: Validates canonical address and alignment. Traverses PML4 -> PDPT -> PD -> PT. If present and not huge, clears the PT entry (`pt[pt_i] = 0`) and issues `invlpg(vaddr)`.
- **Known Limitations & Reclamation Behavior:**
  - `unmap_page` clears the leaf PT entry but does **not** reclaim empty PT, PD, or PDPT frames back to PMM.
  - If virtual addresses are scattered haphazardly, intermediate table pages remain allocated. In a bounded execution registry (max 64 threads), reserving a compact virtual window limits page table overhead to a known, bounded ceiling.

### 2.3 Kernel Heap Allocator
- **Source:** `kernel/include/memory/kernel_heap.hpp`, `kernel/memory/kernel_heap.cpp`
- **Virtual Address Space:** PML4 Index 320 (`0xFFFFA00000000000` to `0xFFFFA00040000000`, 1 GiB reservation ceiling).
- **Architecture:** Dual-layer allocator:
  - *Backing Region Provider*: Allocates virtual memory in 2 MiB increments (`HEAP_REGION_MIN_SIZE`), backed by PMM physical frames and mapped via VMM `map_page`. Maintains an intrusive frame ledger inside the region metadata.
  - *Intrusive Boundary-Tag Allocator*: Allocates variable-sized blocks with 16-byte alignment (`HeapBlockHeader`), maintaining a doubly linked free list with forward and backward coalescing.
- **Current Stack Allocation Path (MS-03.3):**
  - `allocate_kernel_stack(KernelStack&, size_t)` invokes `kmalloc_aligned(size_bytes, 4096)`.
  - Heap returns a pointer inside an already-mapped 2 MiB region.
  - Because heap regions are fully mapped, there is **no unmapped page** below or above the allocation.
  - A stack overflow descending below `stack.base` writes directly into adjacent heap memory, metadata, or prior allocations rather than faulting.

### 2.4 Execution Stack Subsystem

- **Source:** `kernel/include/execution/stack.hpp`, `kernel/execution/stack.cpp`
- **Descriptor:**
  ```cpp
  struct KernelStack {
      void*  base{nullptr}; // Lowest virtual address of usable buffer
      size_t size{0};       // Total byte capacity
      void*  top{nullptr};  // Highest virtual address (base + size), RSP origin
      bool   owned{false};  // Explicit dynamic ownership flag
  };

```

* **Alignment:** Default size 16 KiB (4 pages), minimum 4 KiB, `base` 4 KiB aligned, `top` 16-byte aligned.
* **Thread Lifecycle Integration:**
* `ThreadControlBlock` contains `KernelStack stack;` by value.
* `ExecutionRegistry::create_thread()`:
1. Validates parent task and available thread slots.
2. Calls `allocate_kernel_stack(stack, stack_size)`.
3. Calls `parent_task->add_thread(new_id)`. If this fails, calls `free_kernel_stack(stack)` and returns `INVALID_THREAD_ID` (transactional rollback).
4. Initializes `ThreadContext` (`rsp = top - 16`, `rip = entry`, `rdi = arg`).


* `ExecutionRegistry::destroy_thread()`: unlinks from task, calls `free_kernel_stack(thread->stack)`, resets descriptor.



### 2.5 Interrupt & Exception Subsystem

* **Source:** `kernel/arch/x86_64/interrupts.cpp`, `kernel/include/arch/x86_64/exception_frame.hpp`
* **Page Fault Vector:** Vector 14 (`#PF`).
* **Handler Flow:**
1. `isr_stub_table[14]` pushes error code, saves all GPRs into a 176-byte `ExceptionFrame`, calls `exception_dispatcher`.
2. `exception_dispatcher` identifies vector 14, calls `handle_page_fault_diagnostics(frame)`.
3. Reads `CR2` via inline assembly `mov %cr2, %0`.
4. Decodes error code bits: Present/Protection (bit 0), Write/Read (bit 1), User/Supervisor (bit 2), Reserved bit (bit 3), Instruction fetch (bit 4).
5. Emits serial diagnostics, dumps full register state, and calls `panic("EXCEPTION", "Fatal CPU exception")`.


* **Zero-Allocation Invariant:**
* The entire exception handling path is zero-allocation and static. It never touches heap, PMM, or dynamic registries.



## 3. Complete Virtual Address Space Map

Auditing the kernel code and existing ADRs reveals the current PML4 index usage:

| PML4 Index | Virtual Address Range | Usage / Subsystem | Mapped By | Backing |
| --- | --- | --- | --- | --- |
| `0 – 255` | `0x0000000000000000` – `0x00007FFFFFFFFFFF` | User-space (lower half, canonical) | Unmapped | Reserved for future process isolation |
| `256` | `0xFFFF800000000000` – `0xFFFF807FFFFFFFFF` | Higher-Half Direct Map (HHDM) | Limine bootloader | 1:1 physical RAM mapping |
| `288` | `0xFFFF900000000000` | VMM Runtime Mapping Self-Test | `VirtualMemoryManager::run_self_test()` | Transient single PMM frame |
| `320` | `0xFFFFA00000000000` – `0xFFFFA00040000000` | Kernel Dynamic Heap (1 GiB ceiling) | `KernelHeap::allocate_region()` | PMM frames in 2 MiB chunks |
| `321 – 444` | `0xFFFFA08000000000` – `0xFFFFDE7FFFFFFFFF` | Unassigned Higher-Half Canonical Space | Unmapped | Available for subsystem reservations |
| `445` | `0xFFFFDEADBEEF0000` | Controlled Page Fault Verification | `kernel_main` test build | Intentionally unmapped |
| `510` | `0xFFFFFFFF70000000` – `0xFFFFFFFF7FFFFFFF` | MMIO Space (Local APIC & I/O APIC) | `LocalApic::initialize()`, `IoApic::initialize()` | Hardware MMIO physical bases |
| `511` | `0xFFFFFFFF80000000` – `0xFFFFFFFFFFFFFFFF` | Kernel ELF Segments (`.text`, `.rodata`, `.data`, `.bss`) & Static Boot Stack (`0xFFFFFFFF80022000`) | Limine ELF loader / linker script | Physical frames allocated at boot |

## 4. Key Architectural Observations for MS-03.4

1. **Heap Incompatibility with Guard Pages (Option A vs Option B):**
* In the heap allocator, adjacent allocations share memory pages within 2 MiB regions. Leaving an unmapped 4 KiB guard page inside a heap block would require carving out an unmapped page inside an otherwise contiguous virtual mapping.
* Doing so would punch holes in the heap free-list allocator, break coalescing logic, and violate heap invariants.
* Therefore, stacks must not be allocated from `KernelHeap`. A dedicated virtual address space region (**Option B**) backed directly by PMM and mapped via VMM is the only clean, robust architecture.


2. **Dedicated Stack Region Selection:**
* A dedicated PML4 slot, such as PML4 Index `352` (`0xFFFFB00000000000`), is canonical, non-overlapping with HHDM (`256`), VMM test (`288`), Heap (`320`), PF test (`445`), APIC (`510`), or Kernel ELF (`511`).
* This provides up to 512 GiB of address space, trivially accommodating bounded kernel stacks with individual guard pages.


3. **Page Table Frame Overhead is Bounded:**
* With `MAX_REGISTRY_THREADS = 64`, managing stacks in a compact virtual reservation ensures that the maximum number of intermediate page tables allocated across the lifetime of the system is strictly bounded, eliminating any leak risk from VMM non-reclamation.


4. **Exception Handling Distinguishability:**
* Guard-page violations occur when `RSP` grows downward into the unmapped guard page immediately below `stack.base`.
* By querying whether the fault address falls within any registered thread's stack guard page, vector 14 can explicitly classify `[FAULT] TYPE=KERNEL_STACK_GUARD` without dynamic allocation.



## 5. Conclusion & Next Steps

WP-00 is complete. The findings confirm that **Option B** (Dedicated PMM-backed stack regions with unmapped guard pages) is architecturally superior, preserves heap integrity, and cleanly separates physical allocation from virtual address protection.

Proceed to **WP-01** (Virtual Address Reservation Design) and **WP-02** (Stack Backing Architecture Decision & ADR-0005).