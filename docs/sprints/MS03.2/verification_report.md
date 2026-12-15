# MS-03.2 Verification Report: Kernel Heap & Dynamic Memory Allocator

**Milestone:** MS-03.2 — Kernel Heap & Dynamic Memory Allocator  
**Status:** COMPLETE / VERIFIED  
**Date:** 2025-02-18  
**Target:** x86-64 Freestanding (Clang++ 19 / ld.lld / NASM / Limine 8.7.0 / QEMU 9.x)

---

## 1. Executive Summary

Milestone MS-03.2 delivers a two-layer, page-backed dynamic memory allocator for the Aryntra operating system kernel. The subsystem operates in canonical higher-half virtual address space at PML4 slot 320 (`0xFFFFA00000000000`–`0xFFFFA00040000000`, 1 GiB reservation ceiling) with zero collisions against existing HHDM, kernel image, APIC MMIO, or scratch regions.

Verification was performed through deterministic in-kernel unit/stress tests, serial marker validation, BIOS boot verification, UEFI (OVMF) boot verification, and controlled Page Fault (`#PF`) regression testing.

---

## 2. Test Suites & Verification Results

### 2.1 Layer 1: Backing Provider Self-Test (`run_backing_self_test`)
* **Objective:** Validate on-demand physical frame allocation from PMM, dynamic page table mapping via VMM, memory write/read integrity, virtual-to-physical translation consistency, and complete reverse-order frame release and unmapping.
* **Checks:**
  1. Region allocation of 2 MiB usable payload capacity (`allocate_region(HEAP_REGION_MIN_SIZE)`).
  2. Header validation (`magic == HEAP_REGION_MAGIC`, `page_count >= 512`, `usable_size >= 1 MiB`).
  3. Memory pattern write/read canaries across boundaries:
     - Start: `0x1122334455667788`
     - Mid: `0xAABBCCDDEEFF0011`
     - End: `0xCAFEBABEDEADBEEF`
  4. VMM translation verification against intrusive frame ledger (`translate(virtual_base) == ledger[0]`).
  5. Region release (`release_region()`) and subsequent translation non-existence check (`translate(usable_start)` returns `false`).
* **Result:** **PASSED** (`[HEAP] Backing provider self-test passed`).

### 2.2 Layer 2: Allocator Self-Test (`run_allocator_self_test`)
* **Objective:** Validate free-list allocation, boundary-tag integrity, block splitting, custom alignment, double-free rejection, reuse, and bidirectional coalescing.
* **Checks:**
  1. **Zero-size rejection:** `allocate(0) == nullptr`.
  2. **Invalid alignment rejection:** `allocate(64, 15) == nullptr` (non-power-of-two rejected).
  3. **Ceiling overflow rejection:** `allocate((CEILING - BASE) + 1) == nullptr`.
  4. **Multi-size allocations:** `allocate(32)`, `allocate(256)`, `allocate(1024)` returning distinct 16-byte aligned pointers with data canaries `0xAA+i`, `0xBB+i`, `0xCC+i`.
  5. **Custom alignment:** `allocate(128, 256)` returning 256-byte aligned pointer.
  6. **Double-free prevention:** `deallocate(p2)` returns `true`; immediate second `deallocate(p2)` returns `false`.
  7. **Block reuse:** `allocate(200)` reuses freed block without errors.
  8. **Bidirectional coalescing:** Sequential allocations `A`, `B`, `C` (128 bytes each); deallocating in order `B`, `A`, `C` coalesces into a contiguous block capable of satisfying `allocate(300)`.
* **Result:** **PASSED** (`[HEAP] Allocator self-tests passed`).

### 2.3 Runtime Integration Demo (`kernel/main.cpp`)
* **Objective:** Validate live dynamic allocation, memory modification, canary verification, and safe deallocation during early boot.
* **Checks:**
  - Allocate 128 bytes via `heap.allocate(128)`.
  - Set canaries `buf[0] = 0xDE`, `buf[127] = 0xAD`.
  - Validate canaries and deallocate.
* **Result:** **PASSED** (`[HEAP] Dynamic allocation demonstration verified`).

---

## 3. System-Level Verification Evidence

### 3.1 BIOS Boot Verification
* Command: `python tools/build.py`
* Result: **PASSED** (45/45 serial markers verified).
* Log excerpt:

```text
[VMM] Mapping integrity verified
[HEAP] Kernel heap initialization started
[HEAP] Backing pages acquired
[HEAP] Virtual mapping established
[HEAP] Free-list allocator initialized
[HEAP] Backing provider self-test passed
[HEAP] Allocator self-tests passed
[HEAP] Dynamic allocation demonstration verified
[MEMORY] Memory subsystem initialization completed
...
[STATUS] Aryntra kernel heap operational
```


### 3.2 UEFI Boot Verification (OVMF)
* Command: `python tools/build.py --target uefi-verify`
* Result: **PASSED** (all boot markers detected under EDK2 OVMF).

### 3.3 Controlled Page Fault (`#PF`) Regression Test
* Command: `python tools/build.py --target exception-verify`
* Result: **PASSED**.
* Fault address: `0xFFFFDEADBEEF0000`, Error Code: `0x00000002` (Write to non-present page).
* Architectural register dump, IDT exception dispatch, and safe kernel halt confirmed intact with heap initialized prior to fault injection.

### 3.4 Hardware Interrupt & Timer Regression Test
* APIC / IOAPIC initialization, vector `0x30` registration, and periodic ticks 1–4 verified without regressions.
* Zero-allocation ISR rule enforced.

---

## 4. Acceptance Criteria Compliance Matrix

| Section | Criterion Description | Status | Evidence |
| :--- | :--- | :--- | :--- |
| §14.1 | PMM & VMM contracts audited before implementation | **PASS** | `docs/sprints/MS03.2/investigation_report.md` |
| §14.2 | Heap virtual range documented and conflict-free | **PASS** | PML4 index 320 (`0xFFFFA00000000000`, 1 GiB), ADR-0004 |
| §14.3 | Backing page ownership clearly assigned and documented | **PASS** | `HeapRegion::frame_ledger()` intrusive ledger |
| §14.4 | Public allocator API and failure behavior documented | **PASS** | `kernel_heap.hpp`, `technical_decisions.md` |
| §14.5 | Single-threaded pre-SMP synchronization documented | **PASS** | Documented in `known_limitations.md` & `ADR-0004` |
| §14.6 | Free-list allocator with splitting, coalescing, alignment | **PASS** | `run_allocator_self_test()` verified |
| §14.7 | Layer 1 & Layer 2 self-tests pass | **PASS** | Serial markers logged in BIOS & UEFI |
| §14.8 | Heap init occurs strictly after PMM/VMM before descriptors | **PASS** | `kernel/main.cpp` section 5c |
| §14.9 | No circular dependencies between memory subsystems | **PASS** | PMM $\to$ VMM $\to$ Heap clean hierarchy |
| §14.10 | No dynamic memory allocation in ISR / timer paths | **PASS** | APIC timer handler unchanged, static context |
| §14.11 | Existing interrupt and timer behavior preserved | **PASS** | Timer ticks 1..4 verified |
| §14.12 | PMM and VMM self-tests continue to pass | **PASS** | Both test suites log success |
| §14.13 | BIOS and UEFI verification pass | **PASS** | Dual-firmware automated CI passes |
| §14.14 | Controlled `#PF` test passes | **PASS** | Vector 14 handling intact |
| §14.15 | Build and CI verification scripts pass | **PASS** | `tools/build.py` clean pass |
| §14.16 | Architecture docs updated | **PASS** | `docs/architecture/OVERVIEW.md` updated |
| §14.17 | Known limitations and technical debt recorded | **PASS** | `docs/sprints/MS03.2/known_limitations.md` |
