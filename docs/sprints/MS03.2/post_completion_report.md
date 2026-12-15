# MS-03.2 Post-Completion Report: Kernel Heap & Dynamic Memory Allocator

**Milestone:** MS-03.2 — Kernel Heap & Dynamic Memory Allocator  
**Status:** COMPLETE  
**Author:** Aryntra OS Core Engineering Team  
**Date:** 2025-02-18  
**Branch:** `feature/ms-03.2-kernel-heap` $\to$ `main`

---

## 1. Milestone Overview & Objectives

Milestone MS-03.2 established a robust, deterministic, and self-verifying dynamic memory management subsystem for the Aryntra operating system kernel. Prior to this milestone, all kernel data structures required static or compile-time sizing. MS-03.2 provides the essential foundation for subsequent scheduler structures, kernel task stacks, capability tables, and device driver buffers.

---

## 2. Work Packages Completed

| Work Package | Title | Status | Implementation Summary |
| :--- | :--- | :--- | :--- |
| **WP-01** | PMM/VMM Interface & Virtual Address Audit | **DONE** | Audited physical frame allocator contracts, virtual memory mapping semantics, and established canonical PML4 slot 320 (`0xFFFFA00000000000`, 1 GiB ceiling). |
| **WP-02** | Architectural Decision Record | **DONE** | Authored and accepted `ADR-0004-KERNEL-HEAP-AND-DYNAMIC-ALLOCATOR-ARCHITECTURE.md`. |
| **WP-03** | Subsystem Interface & Contract Definition | **DONE** | Created `kernel_heap.hpp` with `HeapStats`, `HeapBlockHeader`, `HeapRegion`, and `KernelHeap` public contracts. |
| **WP-04** | Layer 1 Backing Region Management | **DONE** | Implemented `allocate_region()` and `release_region()` with intrusive physical frame ledgers, rollback on partial mapping failure, and translation verification. |
| **WP-05** | Layer 2 Free-List Allocator | **DONE** | Implemented boundary-tag free-list allocator with 16-byte alignment, block splitting, custom power-of-two alignment padding, double-free validation, and bidirectional coalescing. |
| **WP-06** | Self-Test Infrastructure | **DONE** | Implemented `run_backing_self_test()` and `run_allocator_self_test()` covering zero-size, non-power-of-two alignment, ceiling overflow, boundary canaries, reuse, and coalescing. |
| **WP-07** | Technical Debt Audit & Recording | **DONE** | Audited and recorded PMM bitmap sizing debt, VMM table reclamation debt, and heap monotonic VA growth in `known_limitations.md`. |
| **WP-08** | Kernel Integration & CI Verification | **DONE** | Integrated into `kernel/main.cpp` bring-up sequence (section 5c), updated `tools/build.py` expected markers, verified under BIOS, UEFI (OVMF), and controlled `#PF` suites. |

---

## 3. Subsystem Metrics

* **Source Code Footprint:**
- Header: `kernel/include/memory/kernel_heap.hpp` (132 lines)
- Implementation: `kernel/memory/kernel_heap.cpp` (477 lines)
* **Kernel Binary Object Count:** 17 objects (16 previous + `kernel_heap.o`)
* **Minimum Block Payload:** 16 bytes (total block size 48 bytes including 32-byte `HeapBlockHeader`)
* **Default Alignment:** 16 bytes
* **Minimum Region Size:** 2 MiB (512 4 KiB pages)
* **Virtual Address Reservation:** 1 GiB (`0xFFFFA00000000000` to `0xFFFFA00040000000`)

---

## 4. Verification & Quality Gates Summary

1. **Artifact Integrity:** `aryntra_prototype.elf` and `aryntra_kernel.elf` verified 64-bit ELF Class 2.
2. **BIOS Boot Verification:** 45/45 boot markers validated, ending in safe halt.
3. **UEFI Boot Verification:** Automated OVMF boot verified with all heap markers detected.
4. **Exception Handling Regression:** Controlled `#PF` at `0xFFFFDEADBEEF0000` verified with register dump and deterministic halt.
5. **Interrupt/Timer Regression:** Periodic APIC timer ticks 1..4 verified; zero ISR allocation rule confirmed.

---

## 5. Handoff to Milestone MS-04

With MS-03.2 complete, the memory subsystem hierarchy is fully operational:
$$\text{PMM (Physical Frames)} \longrightarrow \text{VMM (Paging \& Translation)} \longrightarrow \text{Kernel Heap (Dynamic Allocations)}$$

The kernel heap is ready to support:
- Task control blocks (`Task`, `Thread`)
- Dynamically allocated kernel execution stacks
- Scheduler run-queues and wait-queues
- Capability table nodes and IPC buffers
