# Aryntra OS — MS-02.3 Initial Technical Investigation Report

**Milestone:** MS-02.3 — Physical and Virtual Memory Management (PMM / VMM)  
**Target Architecture:** x86-64  
**Baseline Git Tag:** `v-M-02.2`  
**Status:** Completed Investigation  

---

## 1. Executive Summary

MS-02.3 establishes the first native memory-management foundation in Aryntra OS. Prior to this milestone, the kernel relied purely on bootloader-provided structures without actively tracking physical frames or managing virtual page tables.

This investigation analyzes the inherited boot environment, memory map representation, Higher-Half Direct Map (HHDM), paging structures, and linker boundaries to ensure a safe, non-destructive PMM/VMM implementation.

---

## 2. Paging & Virtual Memory Baseline

### 2.1 Paging Environment Established by Limine
- Limine initializes 4-level x86-64 paging (`CR0.PG = 1`, `CR4.PAE = 1`, `EFER.LME = 1`, `EFER.LMA = 1`).
- `CR3` holds the physical address of the active PML4 table.
- The kernel is loaded in the negative 2 GiB region (`0xFFFFFFFF80000000` base).
- Limine provides a Higher-Half Direct Map (HHDM) starting at `0xFFFF800000000000` (verified on QEMU BIOS & UEFI).
- Every physical frame $P$ covered by HHDM can be accessed virtually at $V = \text{HHDM\_OFFSET} + P$.

### 2.2 Invariant Rules
1. **Do not replace active page tables carelessly**: The bootloader page tables map the kernel code, stack, HHDM, and ACPI/firmware tables.
2. **HHDM Physical-Virtual Translation**: Any physical frame allocated by the PMM can be read/written by adding `hhdm_offset` to its physical address.
3. **Canonical Address Enforcement**: Virtual addresses must be in canonical form (bits 47–63 sign-extended).

---

## 3. Physical Memory Map & Classification

### 3.1 Observed Entries
- **BIOS Boot**: 14 entries (Usable RAM: ~254 MiB in 256M VM).
- **UEFI Boot**: 35–39 entries (Usable RAM: ~248 MiB in 256M VM).

### 3.2 Memory Types (Limine Protocol)
- `0: Usable RAM` — Available for frame allocation.
- `1: Reserved` — MMIO / BIOS ROM / ACPI NVS; never allocate.
- `2: ACPI Reclaimable` — ACPI tables; preserve.
- `3: ACPI NVS` — Non-volatile storage; preserve.
- `4: Bad Memory` — Defective RAM; never allocate.
- `5: Bootloader Reclaimable` — Limine boot structures; preserve during MS-02.3.
- `6: Kernel and Modules` — ELF binary segments; protect from allocation.
- `7: Framebuffer` — Display buffer; protect.

### 3.3 Protected Regions Inventory
1. **Kernel ELF Binary**: Defined between `_kernel_start` and `_kernel_end` in physical memory.
2. **Boot Stack**: Top at `0xFFFFFFFF80013000` (16 KiB reserved).
3. **PMM Bitmap Storage**: Placed within the first sufficiently large usable RAM block and marked as allocated.
4. **Boot Info & Limine structures**: Protected under `Bootloader Reclaimable` and `Kernel and Modules`.
5. **Page Tables**: CR3 hierarchy pages are preserved.

---

## 4. Allocator Strategy Decision

A **Bitmap Frame Allocator** is selected for MS-02.3:
- **Frame Size:** 4096 bytes (4 KiB).
- **Tracking:** 1 bit per 4 KiB frame (1 = allocated/reserved, 0 = free).
- **Metadata Overhead:** 1 byte tracks 8 frames (32 KiB RAM). For a 256 MiB physical address space, bitmap is only 8 KiB (2 frames). For 4 GiB space, bitmap is 128 KiB (32 frames).
- **Deterministic:** Frame index $I \iff \text{Physical Address } I \times 4096$.

---

## 5. Subsystem Boundaries

- **PMM**: Operates strictly on physical addresses (returns `uint64_t phys_addr`).
- **HHDM Helper**: Translates `phys_addr` $\leftrightarrow$ `virt_addr` via `HHDM_OFFSET`.
- **VMM**: Uses PMM to allocate page tables and walks/maps 4-level page tables via HHDM virtual pointers.