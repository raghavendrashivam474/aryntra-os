# Aryntra OS — MS-02.3 Sprint Completion Report

**Milestone:** MS-02.3 — Physical and Virtual Memory Management (PMM / VMM)  
**Baseline Tag:** `v-M-02.2`  
**Delivery Tag:** `v-M-02.3`  
**Status:** Complete & Fully Validated  

---

## 1. Milestone Objectives Achieved

- [x] **Objective A — Physical Memory Model & Frame Allocator**: Implemented a robust bitmap-based physical frame allocator (`PhysicalMemoryManager`) that classifies memory map regions, reserves metadata, protects kernel image and stack, allocates and releases 4 KiB frames, and provides runtime memory statistics.
- [x] **Objective B — Virtual Memory Management Foundation**: Implemented `VirtualMemoryManager` capable of inspecting 4-level x86-64 page tables via active `CR3`, translating canonical virtual addresses to physical frames, and performing controlled page mapping and unmapping in reserved test regions with TLB invalidation.
- [x] **Objective C — Subsystem Integration**: PMM and VMM are decoupled and communicate through clean contracts. Page table structures are dynamically allocated from PMM and accessed via HHDM virtual addresses.
- [x] **Objective D — Multi-Firmware Demonstration**: Verified parity across SeaBIOS (BIOS) and OVMF (UEFI) boot flows under automated QEMU test harness.

---

## 2. Acceptance Criteria Verification Matrix

| Criterion | Description | Status | Evidence |
|---|---|---|---|
| **AC-01** | Existing BIOS and UEFI boot paths remain operational | **PASSED** | Automated tests pass for both `boot-verify` and `uefi-verify`. |
| **AC-02** | Normalized `BootInfo` contract preserved | **PASSED** | `BootInfo` contains `MemoryRegion` array populated by `handoff.cpp`. |
| **AC-03** | Current paging environment investigated & documented | **PASSED** | Detailed in `investigation_report.md`. |
| **AC-04** | Memory-map entries validated and classified | **PASSED** | 8 memory types classified without hardcoding entry counts. |
| **AC-05** | Reserved and protected memory cannot be allocated | **PASSED** | PMM protects IVT, PMM bitmap, kernel binary, and stack. |
| **AC-06** | PMM initializes from bootloader memory map | **PASSED** | Initializes dynamically across 14 (BIOS) and 35-39 (UEFI) entries. |
| **AC-07** | PMM allocates aligned, non-overlapping frames | **PASSED** | Verified in `PhysicalMemoryManager::run_self_test()`. |
| **AC-08** | PMM releases eligible frames & rejects invalid operations | **PASSED** | Double release and misaligned release are rejected. |
| **AC-09** | PMM statistics remain consistent | **PASSED** | Total, usable, free, and allocated frame accounting verified. |
| **AC-10** | Allocator metadata does not overlap tracked memory | **PASSED** | Bitmap frames marked allocated during initialization. |
| **AC-11** | VMM inspects existing paging environment safely | **PASSED** | CR3 active table parsed; kernel mappings translated. |
| **AC-12** | Virtual-to-physical translation verified | **PASSED** | Tested for kernel base (`0xFFFFFFFF80000000`) and test pages. |
| **AC-13** | HHDM behavior documented | **PASSED** | Documented in `technical_decisions.md` and `investigation_report.md`. |
| **AC-14** | Controlled page mapping in reserved test region | **PASSED** | Tested with pattern write verification at `0xFFFF900000000000`. |
| **AC-15** | Existing kernel mappings remain intact | **PASSED** | Kernel continues executing and reporting diagnostics. |
| **AC-16** | Page table frames obtained through PMM | **PASSED** | VMM requests physical frames from PMM when tables are missing. |
| **AC-17** | Alignment, permissions, conflicts, TLB invalidation handled | **PASSED** | `invlpg` executed; existing mapping conflicts rejected. |
| **AC-18** | PMM and VMM error paths tested | **PASSED** | Verified via self-tests. |
| **AC-19** | Build and CI verification pass | **PASSED** | `python tools/build.py --target all` clean pass. |
| **AC-20** | Sprint documentation complete | **PASSED** | All 6 reports in `docs/sprints/MS02.3/` written. |
| **AC-21** | Reproducible demonstration available | **PASSED** | Serial boot log matches brief specification. |
| **AC-22** | No unapproved architectural drift | **PASSED** | Clean diffs, no unrelated modifications. |