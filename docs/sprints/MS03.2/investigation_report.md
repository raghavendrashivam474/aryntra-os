# MS-03.2 Investigation Report: Memory Architecture & Subsystem Audit

**Status:** Completed and Verified (Stage 0)  
**Target:** Aryntra OS x86-64 Kernel

## 1. Repository Baseline & Environment
- **Baseline Commit:** `5d2b9c3` (Merge pull request #8, tagged `v-M-03.1` at commit `c48790c`).
- **Feature Branch:** `feature/ms-03.2-kernel-heap`.
- **Toolchain:** Clang/LLD with freestanding C++20, NASM ELF64.
- **Linker Script:** `scripts/linker/kernel.ld` (verified active via `tools/build.py:285`).
  - Kernel Virtual Base: `0xFFFFFFFF80000000` (PML4 slot 511).
  - Kernel Export Symbols: `__kernel_start`, `__kernel_end`.

## 2. Memory Map & Virtual Address Space Layout

Audit of hardcoded virtual addresses and paging structures establishes the following higher-half layout:

| PML4 Slot | Virtual Address Base | Size / Purpose | Subsystem Owner | Verification Source |
|---|---|---|---|---|
| 256 | `0xFFFF800000000000` | Direct Physical Map (HHDM) | Bootloader / PMM | `boot_info.hhdm_offset` |
| 288 | `0xFFFF900000000000` | Scratch Test Page (4 KiB) | VMM Self-Test | `virtual_memory.cpp:202` |
| **320** | **`0xFFFFA00000000000`** | **Kernel Heap Managed Range (1 GiB max)** | **Heap Allocator (MS-03.2)** | **ADR-0004** |
| 445 | `0xFFFFDEADBEEF0000` | Controlled #PF Test Address | Exception Test | `main.cpp:297` |
| 510 | `0xFFFFFF7000000000` | MMIO Local APIC / IO APIC | APIC Drivers | `apic_registers.hpp:16-17` |
| 511 | `0xFFFFFFFF80000000` | Higher-Half Kernel ELF Image | Linker / Kernel Core | `kernel.ld:18` |

The allocated range `0xFFFFA00000000000` (PML4 entry 320) is completely clear of all existing mappings, providing a conflict-free 1 GiB virtual reservation.

## 3. Subsystem API Audits

### 3.1 Physical Memory Manager (`kernel/memory/physical_memory.cpp`)
- `allocate_frame(uint64_t& physical_address)`:
  - Allocates one 4 KiB frame.
  - Returns `bool` (`true` on success, `false` on exhaustion).
  - Out-parameter `physical_address` is guaranteed 4 KiB aligned (`f * PAGE_SIZE`).
  - Does NOT support multi-frame contiguous allocation.
- `release_frame(uint64_t physical_address)`:
  - Verifies 4 KiB alignment and bounds (`frame_index < m_total_frames`).
  - Detects double-free via bitmap test (`!test_bit(frame_index)`).
  - Returns `bool` (`false` on invalid input or double-free).
  - **Ownership Limitation:** PMM does not track which subsystem allocated a frame. The heap must maintain its own frame ledger.

### 3.2 Virtual Memory Manager (`kernel/memory/virtual_memory.cpp`)
- `map_page(uint64_t virtual_address, uint64_t physical_address, uint64_t flags)`:
  - Validates canonical address and 4 KiB page alignment.
  - Allocates missing intermediate paging tables (PDPT, PD, PT) via `m_pmm->allocate_frame()`.
  - Refuses to overwrite existing mapping (`pt[pt_i] & PageFlags::PRESENT` returns `false`).
  - Flushes TLB entry via `invlpg`.
- `unmap_page(uint64_t virtual_address)`:
  - Clears PTE (`pt[pt_i] = 0`) and calls `invlpg`.
  - **CRITICAL FINDING:** `unmap_page` **does NOT free the underlying physical frame**.
  - **CRITICAL FINDING:** `unmap_page` **does NOT reclaim intermediate page table frames** (WP-07 debt).
- `translate(uint64_t virtual_address, uint64_t& physical_address)`:
  - Returns `true` if mapped, populating `physical_address`.
  - Functions as safe probe to verify virtual range availability.

## 4. Technical Debts Audit (WP-07)
1. **PMM Bitmap Sizing (`physical_memory.cpp:95-112`):** Sizing uses `highest_address` across all boot descriptors including MMIO/reserved holes. Confirmed intact; remediation deferred to avoid destabilizing PMM.
2. **VMM Intermediate Table Reclamation (`virtual_memory.cpp:163-192`):** Unmapping clears leaf PTEs but leaves intermediate tables allocated. Confirmed intact; documented in `known_limitations.md`.

## 5. Integration Sequence Audit
In `kernel/main.cpp`, the initialization order is:
1. Serial COM1 Init
2. Boot info validation
3. PMM initialization & self-tests (`lines 162-187`)
4. VMM initialization & self-tests (`lines 190-212`)
5. **[NEW HEAP INIT SLOT]** — Between line 214 and 216.
6. CPU Descriptors & TSS (`line 219`)
7. APIC & Timer (`line 230-268`)
8. Interrupt enablement (`sti`, `line 271`)

Initializing the heap at Step 5 runs it in a fully quiescent, single-core, pre-interrupt environment with working PMM and VMM.
