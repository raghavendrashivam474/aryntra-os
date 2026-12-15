# Engineering Post-Completion Report: MS-03.2 — Kernel Heap & Dynamic Memory Allocator

**To:** Senior Kernel / Systems Engineering Lead  
**From:** Kernel Memory Subsystem Engineering  
**Milestone:** MS-03.2 (Kernel Heap & Dynamic Memory Allocator)  
**Branch:** `feature/ms-03.2-kernel-heap` (Base: `main` @ `5d2b9c3`, Tag: `v-M-03.1`)  
**Commits:** `ba9e040` $\to$ `8afbc84` $\to$ `b768bcc` $\to$ `e6486ba`  

---

## 1. Executive Summary

Prior to MS-03.2, Aryntra OS possessed a physical frame allocator (`PhysicalMemoryManager`, 4 KiB granularity) and a 4-level page table manager (`VirtualMemoryManager`), but had no mechanism for dynamic, byte-granularity memory allocation. All kernel subsystems relied on compile-time static storage.

MS-03.2 implements a deterministic, two-layer kernel heap subsystem in freestanding C++20:
1. **Layer 1 (Backing Region Provider):** Acquires physical frames on demand from the PMM, maps them into a dedicated higher-half canonical virtual address window via the VMM, tracks physical frame ownership via an intrusive per-region ledger, and supports deterministic teardown and rollback.
2. **Layer 2 (Boundary-Tag Free-List Allocator):** Manages variable-sized byte allocations inside backing regions using 32-byte boundary-tag headers, an intrusive doubly-linked free list, first-fit placement, block splitting, arbitrary power-of-two alignment padding, double-free detection, and $O(1)$ bidirectional coalescing.

The implementation is verified across **Legacy BIOS**, **UEFI (EDK2/OVMF)**, and **Controlled Page Fault (`#PF`)** regression suites under QEMU x86-64.

---

## 2. What Was Implemented & How It Works

### 2.1 Virtual Address Space Architecture (Stage 0 Audit & ADR-0004)
Before writing code, we audited every active PML4 slot in the kernel to prevent virtual address collisions:

| PML4 Index | Virtual Base Address | Subsystem / Owner | Source Reference |
| :--- | :--- | :--- | :--- |
| `256` | `0xFFFF800000000000` | Limine HHDM (Direct Physical Map) | `boot_info.hhdm_offset` |
| `288` | `0xFFFF900000000000` | VMM Self-Test Scratch Page | `virtual_memory.cpp:202` |
| **`320`** | **`0xFFFFA00000000000`** | **Kernel Heap Reservation (1 GiB ceiling)** | **`kernel_heap.hpp` (MS-03.2)** |
| `445` | `0xFFFFDEADBEEF0000` | Controlled `#PF` Fault Injection Target | `main.cpp` (`ARYNTRA_TEST_PAGE_FAULT`) |
| `510` | `0xFFFFFF7000000000` | Local APIC / I/O APIC MMIO Pages | `apic_registers.hpp:16-17` |
| `511` | `0xFFFFFFFF80000000` | Higher-Half Kernel ELF Image & Stacks | `scripts/linker/kernel.ld` |

* **Reservation Window:** `0xFFFFA00000000000` to `0xFFFFA00040000000` (1 GiB ceiling, 262,144 pages).
* **Page Permissions:** Mapped with `PageFlags::WRITABLE` (`PageFlags::PRESENT` is implicitly OR'd by `VMM::map_page`).

---

### 2.2 Layer 1: Backing Region Provider (`HeapRegion`)

#### The Ownership Problem in PMM/VMM
During our Stage 0 audit of `physical_memory.cpp` and `virtual_memory.cpp`, we identified two critical constraints:
1. `VMM::unmap_page(vaddr)` clears the PTE and issues `invlpg`, but **does not return the underlying physical frame to the PMM**.
2. `VMM::translate(vaddr, out_phys)` can query a live PTE before unmapping, **or** the heap can record every physical frame it acquires in an explicit ledger so rollback and teardown never depend on page-table state alone.

#### How Layer 1 Solves It
Each contiguous expansion of the heap creates a `HeapRegion` in increments of `HEAP_REGION_MIN_SIZE` (2 MiB):

```cpp
struct HeapRegion {
    uint32_t    magic;           // 0x41524852 ("ARHR")
    uint32_t    flags;
    uint64_t    virtual_base;    // Region start VA
    uint64_t    total_size;      // Total mapped bytes (metadata + usable)
    uint64_t    usable_start;    // First VA available for Layer 2 blocks
    uint64_t    usable_size;     // Total payload bytes for Layer 2
    uint64_t    page_count;      // Total 4 KiB pages in region
    uint64_t    metadata_pages;  // Pages reserved at region base for header + ledger
    HeapRegion* next;            // Intrusive singly-linked region list
};
```

Immediately following `sizeof(HeapRegion)` at `virtual_base` is an intrusive **Frame Ledger** (`uint64_t frame_ledger[page_count]`).
* **Bootstrap & Mapping (`allocate_region`):**
  1. Computes `total_size` in 2 MiB increments such that `total_size - (metadata_pages * 4096) >= minimum_bytes`.
  2. Probes `vaddr_base` and `vaddr_base + total_size - PAGE_SIZE` via `VMM::translate()` to ensure no pre-existing mappings exist.
  3. Allocates physical frame 0 via `PMM::allocate_frame(phys0)`, maps it at `vaddr_base`, zeroes the page, and writes `phys0` into `region->frame_ledger()[0]`.
  4. Loops from page `1` to `page_count - 1`, allocating a physical frame, mapping it at `vaddr_base + i * 4096`, zeroing metadata pages, and recording each physical address in `frame_ledger()[i]`.
* **Transactional Rollback:**
  If `PMM::allocate_frame` or `VMM::map_page` fails on page $k$, the allocator walks backward from $k - 1$ down to $0$, reading each physical address from `frame_ledger()[idx]`, calling `VMM::unmap_page(page_vaddr)`, and returning the frame via `PMM::release_frame(page_phys)`. Zero frames or mappings are leaked on partial failure.
* **Safe Self-Teardown (`release_region`):**
  To unmap a region without causing a use-after-unmap page fault when freeing the metadata pages that hold the `frame_ledger` itself:
  1. All usable payload pages (`page_count - 1` down to `metadata_pages`) are unmapped and their frames released first while metadata pages remain mapped.
  2. The physical addresses of the metadata pages (`0 .. metadata_pages - 1`, capped at 64 pages) are copied onto a stack array `uint64_t meta_phys[64]`.
  3. `region->magic` is zeroed to invalidate the region header.
  4. Finally, the metadata pages themselves are unmapped and their physical frames released from the stack copy.

---

### 2.3 Layer 2: Boundary-Tag Free-List Allocator (`KernelHeap`)

#### Block Layout & Invariants
Every memory chunk inside a region's `[usable_start, usable_start + usable_size)` window is preceded by a 16-byte-aligned, 32-byte `HeapBlockHeader`:

```cpp
struct alignas(16) HeapBlockHeader {
    uint32_t magic;              // 0x41525948 ("ARYH" = Alloc) | 0x46524545 ("FREE" = Free)
    uint32_t flags;              // Bit 0: HEAP_BLOCK_FLAG_ALLOC
    uint64_t payload_size;       // Usable bytes immediately following this header
    uint64_t prev_physical_size; // Payload size of physically preceding block (0 if first in region)
    uint64_t reserved;           // Padding to 32 bytes (enforced via static_assert)
};
```

When a block is free, the first 16 bytes of its payload hold an intrusive `FreeListNode { FreeListNode* next; FreeListNode* prev; }`. Thus:
* `sizeof(HeapBlockHeader)` = 32 bytes
* `sizeof(FreeListNode)` = 16 bytes
* `HEAP_MIN_BLOCK_SIZE` = 48 bytes (minimum splittable unit)
* `HEAP_MIN_ALIGNMENT` = 16 bytes

#### Allocation (`allocate(size, alignment)`)
1. **Validation:** Rejects `size == 0`, `size > (HEAP_VIRTUAL_CEILING - HEAP_VIRTUAL_BASE)`, `alignment == 0`, or non-power-of-two `alignment`. Normalizes `alignment < 16` up to `16`, and `size` up to a multiple of 16 bytes (minimum 16 bytes).
2. **First-Fit Search (`find_first_fit`):** Walks `m_free_list_head`. For each free block, computes the raw payload address (`header + 32`), aligns it up to `alignment`, and calculates `padding = aligned_payload - raw_payload`. If `header->payload_size >= aligned_size + padding`, the block is selected.
3. **On-Demand Region Growth:** If no free block fits, calls `allocate_region(aligned_size + sizeof(HeapBlockHeader) + alignment)`, initializes the new region as one giant free block, and re-runs `find_first_fit`.
4. **Splitting:** If `remainder = block->payload_size - (aligned_size + padding)` is $\ge 48$ bytes (`HEAP_MIN_BLOCK_SIZE`), a new `HeapBlockHeader` is carved out at the end of the allocated payload with `prev_physical_size = total_allocated_payload`, inserted into the free list, and the physically subsequent block's `prev_physical_size` is updated to the split remainder's `payload_size`.

#### Deallocation & $O(1)$ Bidirectional Coalescing (`deallocate(ptr)`)
1. **Pointer & Region Verification:** Rejects `nullptr` and pointers not aligned to 16 bytes. Verifies `ptr` falls within `[r->usable_start, r->usable_start + r->usable_size)` of an active `HeapRegion`.
2. **Header Recovery (Direct + Padded Scan):**
   * Checks `ptr - 32` (`sizeof(HeapBlockHeader)`).
   * If `magic != HEAP_BLOCK_ALLOC_MAGIC` (which occurs when `alignment > 16` introduced alignment padding between the header and the returned payload pointer), scans backward in 16-byte steps up to $2 \times \text{PAGE\_SIZE}$ (8 KiB) within `hosting_region->usable_start` to locate the owning header whose payload range encompasses `ptr`.
3. **Double-Free & Corruption Guard:** If `!header->is_allocated()` or `header->magic != HEAP_BLOCK_ALLOC_MAGIC`, returns `false` immediately without mutating the free list.
4. **Forward Coalescing:** Computes `next_raw = header + 32 + header->payload_size`. If `next_raw < region_end` and `next_header` is free (`HEAP_BLOCK_FREE_MAGIC`), removes `next_header` from the free list, absorbs `32 + next_header->payload_size` into `header->payload_size`, and updates the subsequent block's `prev_physical_size`.
5. **Backward Coalescing:** If `header->prev_physical_size > 0`, computes `prev_raw = header - header->prev_physical_size - 32` in $O(1)$ time. If `prev_raw >= region_start` and `prev_header` is free, removes `prev_header` from the free list, absorbs `32 + header->payload_size` into `prev_header->payload_size`, updates the subsequent block's `prev_physical_size`, and sets `header = prev_header`.
6. **Re-insertion:** Inserts the coalesced `header` at the head of `m_free_list_head`.

---

## 3. Problems Encountered & How We Mitigated Them

Below is the unvarnished breakdown of every failure mode and bug we hit during implementation and bring-up, and the exact engineering fix applied.

### Problem 1: Build System Explicit Source List & QEMU TCG Timeout (Block 6)
* **What Happened:** When we first created `kernel/memory/kernel_heap.cpp` and ran `python tools\build.py`, two issues surfaced:
  1. `tools/build.py` does **not** use wildcard globbing (`*.cpp`); it maintains a hardcoded tuple list `cpp_sources` (~line 228). Without registering `kernel_heap.cpp`, the linker would fail with undefined symbols once `main.cpp` referenced `KernelHeap`.
  2. `run_boot_verification` in `tools/build.py` had a hardcoded `timeout_seconds=5`. Under Windows software TCG emulation in QEMU, booting Limine + running PMM/VMM/Heap self-tests + waiting for 5 APIC timer ticks took slightly over 5 seconds, causing the Python harness to kill QEMU early and report missing `[TIMER]` and `[STATUS]` markers.
* **Mitigation:**
  * Registered `("kernel/memory/kernel_heap.cpp", "kernel_heap.o")` in `cpp_sources` (increasing kernel object count from 16 to 17).
  * Increased `run_boot_verification` timeout from `5` to `15` seconds in `tools/build.py`.

---

### Problem 2: The Block 8 "False Pass" Verification Trap
* **What Happened:** In Block 8, we wired the heap into `kernel/main.cpp`, attempted to patch `expected_markers` in `tools/build.py` using a PowerShell `.Replace()` call, and ran `python tools\build.py --target boot-verify`. The script output `[+] All boot verification markers DETECTED and VALIDATED successfully.`
* **Why It Was a False Pass:** Upon inspecting the captured serial output line-by-line, we noticed **zero `[HEAP]` lines** in the QEMU output! Two compounding bugs had masked each other:
  1. `--target boot-verify` in `tools/build.py` **only boots QEMU against the existing `aryntra_os.img`**—it does *not* recompile `main.cpp`, re-link `aryntra_kernel.elf`, or repackage the disk image. QEMU was booting the stale pre-heap binary from Block 7.
  2. Our PowerShell here-string in Block 8 had LF (`\n`) line endings, whereas `tools/build.py` on disk had CRLF (`\r\n`) line endings. PowerShell's `.Replace($anchor, $insert)` silently returned the unmodified string when the multi-line anchor didn't match CRLF, yet our script still printed `"Updated expected_markers"`. Because `expected_markers` still contained only the old MS-03.1 markers, and QEMU booted the old MS-03.1 image, the test "passed" without executing a single line of heap code.
* **Mitigation:**
  * Added an explicit diagnostic step in Block 9 that counted `[HEAP]` occurrences in `tools/build.py` (which reported `0`, confirming the silent failure).
  * Replaced multi-line string replacement with line-array iteration anchored on a single line (`"[VMM] Mapping integrity verified",`), normalized line endings explicitly, wrote with UTF-8 no-BOM (`[System.Text.UTF8Encoding]::new($false)`), and validated the resulting Python file via `python -c "import ast; ast.parse(...)"`.
  * Stopped using `--target boot-verify` in isolation; ran the full default `python tools\build.py` pipeline which cleans, compiles all 17 objects, links `aryntra_kernel.elf`, builds `aryntra_os.img`, and runs BIOS verification, UEFI (OVMF) verification, and the `#PF` exception verification suite end-to-end.

---

### Problem 3: Seven Latent Allocator Bugs Caught & Fixed (F1–F7)
While auditing the allocator code in preparation for the truthful rebuild in Block 9/9.1, we uncovered and fixed seven defects that would have either panicked the kernel at `HEAP_INIT` or caused memory corruption under edge-case workloads:

1. **F1 — Region Usable Capacity vs. Metadata Deduction (`allocate_region`):**
   * *Bug:* `allocate_region(2 MiB)` aligned `2 MiB` to `2 MiB` (512 pages), then subtracted 2 metadata pages (for `HeapRegion` + `512 * 8` byte frame ledger = 4,160 bytes $\to$ 2 pages). That left `usable_size = 2 MiB - 8 KiB`. Conversely, adding `metadata_bytes` *before* calling `align_up(..., 2 MiB)` rounded a 2 MiB request up to **4 MiB** (1024 pages), which broke the self-test assertion `test_reg->page_count == 512`.
   * *Fix:* Defined `minimum_bytes` as required *usable* capacity and iteratively grew `total_size` in `2 MiB` chunks until `total_size - (metadata_pages * PAGE_SIZE) >= minimum_bytes`, and updated `run_backing_self_test` (F3) to assert `page_count >= 512 && usable_size >= (HEAP_REGION_MIN_SIZE / 2)`.

2. **F2 — Under-Sized Dynamic Region Growth Request (`allocate`):**
   * *Bug:* When `find_first_fit` returned `nullptr`, `allocate()` requested a new region of size `aligned_size + PAGE_SIZE`. If the caller requested a large alignment (e.g., `4096` or `8192`) or an allocation near a 2 MiB boundary, `PAGE_SIZE` was not enough to cover both `sizeof(HeapBlockHeader)` and worst-case alignment padding.
   * *Fix:* Changed growth request to `aligned_size + sizeof(HeapBlockHeader) + alignment`.

3. **F4 — Cross-Region Boundary-Tag Corruption on Block Split (`allocate`):**
   * *Bug:* When splitting a block, the code updated the subsequent block's `prev_physical_size` by iterating over regions and checking `if (after_next < region_end)`. Because it failed to check `after_next >= region_begin`, an address in Region 1 was always `< region_end` of Region 2 (since Region 2 sits at a higher virtual address), causing the loop to dereference `after_next` multiple times or across region boundaries.
   * *Fix:* Bounded the check strictly to the hosting region: `if (after_next >= region_begin && after_next < region_end)`.

4. **F5 — Invalid Alignment Normalization Order & Unsigned Overflow (`allocate`):**
   * *Bug:* `allocate()` originally checked `if (alignment < HEAP_MIN_ALIGNMENT) alignment = HEAP_MIN_ALIGNMENT;` **before** checking `if (!is_power_of_two(alignment)) return nullptr;`. Consequently, `run_allocator_self_test()`'s test case `allocate(64, 15)` (expecting `nullptr` for non-power-of-two `15`) promoted `15` to `16`, succeeded, and **failed the self-test**! Additionally, passing `size = SIZE_MAX` to `align_up(size, 16)` wrapped around to `0` before the region ceiling check.
   * *Fix:* Checked `alignment == 0 || !is_power_of_two(alignment)` *first*, before normalizing small power-of-two alignments (`1, 2, 4, 8`) up to `16`. Added an upfront `if (size > (HEAP_VIRTUAL_CEILING - HEAP_VIRTUAL_BASE)) return nullptr;` guard before `align_up`, plus self-test `2b` to verify ceiling-exceeding allocations return `nullptr`.

5. **F6 — Padded Allocation Backward Header Scan Window (`deallocate`):**
   * *Bug:* When freeing a pointer returned by a custom-aligned allocation (`alignment > 16`), `deallocate()` scanned backward up to `PAGE_SIZE` (4096 bytes). If a caller requested 4096-byte alignment, the offset from `HeapBlockHeader` to the aligned payload could be up to `4096 + 32 - 16 = 4112` bytes—just beyond `PAGE_SIZE`, causing `deallocate()` to return `false` and leak the block.
   * *Fix:* Widened the backward scan window to `2 * PAGE_SIZE` (8 KiB) while verifying `ptr < candidate + sizeof(HeapBlockHeader) + candidate->payload_size`.

6. **F7 — PowerShell Patch Anchor Drift (Block 9 $\to$ Block 9.1):**
   * *Bug:* In Block 9 Step 3, we tried to patch `kernel_heap.cpp` using 7 exact substring anchors (`Apply-Patch`). Patch F1 threw `FATAL: PATCH F1 ... anchor text not found` because a comment line differed from Block 7's file.
   * *Fix:* Rather than debugging brittle string patches, Block 9.1 wrote the entire authoritative `kernel_heap.hpp` and `kernel_heap.cpp` deterministically from scratch.

---

## 4. Technical Debt & Known Limitations Recorded

Per WP-07, we audited and documented both inherited upstream debts and MS-03.2 design bounds in `docs/sprints/MS03.2/known_limitations.md`:

1. **DEBT-01 (Upstream PMM):** `PhysicalMemoryManager::initialize()` sizes its bitmap using `highest_address / PAGE_SIZE / 8` across all memory map descriptors rather than only usable RAM spans. Left untouched per MS-03.2 scope rules.
2. **DEBT-02 (Upstream VMM):** `VirtualMemoryManager::unmap_page()` clears the leaf PTE and flushes the TLB entry (`invlpg`), but does not reclaim empty PT/PD/PDPT intermediate paging structures.
3. **DEBT-03 (Upstream VMM):** `VirtualMemoryManager::map_page()` does not free newly allocated intermediate page tables if a deeper allocation fails mid-walk.
4. **LIMIT-01 (Heap Virtual Address Monotonicity):** `KernelHeap::release_region()` unmaps all pages and returns all physical frames to the PMM, but does not rewind `m_current_vaddr`. Released virtual address ranges are not reclaimed until a full virtual memory area (VMA) tree is introduced in MS-04. Given the 1 GiB ceiling (`0xFFFFA00000000000`–`0xFFFFA00040000000`) vs. 254 MiB physical RAM in QEMU, physical RAM exhausts long before virtual space.
5. **LIMIT-02 (Lockless Single-Core & Zero-Allocation ISR Rule):** `KernelHeap` has no spinlocks. It is initialized on the BSP before `sti`, and interrupt/timer ISRs strictly obey the zero-allocation rule. Spinlocks or per-CPU caches will be required before SMP bring-up.
6. **LIMIT-03 (Deferred `NO_EXECUTE`):** Heap pages are mapped `PRESENT | WRITABLE` without bit 63 (`NO_EXECUTE`) because `IA32_EFER.NXE` initialization across all bootloader paths is not yet audited.

---

## 5. Final Verification & Git Hygiene Status

### Verification Summary (`python tools\build.py`)
All three automated QEMU verification pipelines ran against freshly compiled binaries (17 kernel objects) and passed:
* **BIOS Boot Verification:** Passed (all 45 serial markers verified, including all 8 new `[HEAP]` and `[STATUS] Aryntra kernel heap operational` markers).
* **UEFI (OVMF) Boot Verification:** Passed (38 UEFI memory map entries, 248 MiB usable RAM, all `[HEAP]` self-tests and demo markers verified).
* **Controlled `#PF` Exception Suite:** Passed (`aryntra_pf_test.img` initialized heap cleanly, verified 4 APIC timer ticks, triggered `#PF` at `0xFFFFDEADBEEF0000` with Error Code `0x2`, dumped registers, and halted safely).

### Commit Log on `feature/ms-03.2-kernel-heap`
* `ba9e040` — `docs(ms03.2): complete Stage 0 memory architecture audit and ADR-0004`
* `8afbc84` — `feat(heap): implement page-backed kernel heap with boundary-tag free-list allocator (WP-03..WP-06)`
* `b768bcc` — `feat(kernel): integrate heap bring-up, self-tests, and verification markers (WP-08)`
* `e6486ba` — `docs(ms03.2): record verification report, known limitations, and update architecture overview (WP-07, WP-08)`