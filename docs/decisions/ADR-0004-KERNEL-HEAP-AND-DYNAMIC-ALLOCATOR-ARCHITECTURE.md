# ADR-0004: Kernel Heap and Dynamic Allocator Architecture

- **Status:** Accepted
- **Date:** 2025-03-08
- **Milestone:** MS-03.2
- **Author:** Aryntra OS Core Architecture Team

## Context
Aryntra OS completed baseline MS-03.1 with functional PMM (4 KiB bitmap frame allocation), VMM (4-level paging), IDT, APIC, and hardware timer subsystems. The kernel lacks byte-granularity dynamic memory management. Future milestones require dynamic allocation for task control blocks, scheduler queues, kernel stacks, and capability registries.

## Decision
1. **Architecture:** Implement a two-layer memory allocator:
   - Page-backed heap region provider interfacing with PMM and VMM.
   - Intrusive doubly-linked free-list allocator supporting first-fit allocation, block splitting, and immediate boundary-tag coalescing.
2. **Virtual Address Space Reservation:**
   - Reserve virtual base `0xFFFFA00000000000` (PML4 slot 320) for the kernel heap with a 1 GiB virtual ceiling.
3. **Paging Permissions:**
   - Map heap pages with `PageFlags::PRESENT | PageFlags::WRITABLE`.
4. **Metadata & Alignment:**
   - Use an intrusive 32-byte block header with magic canaries and boundary-tag tracking.
   - Default alignment is 16 bytes.
5. **Ownership Lifecycle:**
   - The heap region provider maintains an explicit physical frame ledger for every mapped page, ensuring accurate frame release upon heap destruction.
6. **Concurrency:**
   - Initial implementation targets single-core pre-scheduling execution. Heap allocation from interrupt service routines (ISRs) is strictly prohibited.

## Consequences
### Positive
- Predictable, deterministic byte-granularity allocations.
- Re-entrancy hazards in ISRs are prevented by contract.
- Physical frame leaks are eliminated via region frame accounting.
- Independent of C++ runtime, RTTI, or exceptions.

### Negative / Trade-offs
- Free-list search is $O(N)$ with respect to free blocks (acceptable for early kernel services; upgradable to slab/buddy in future milestones).
- Intermediate page tables created during heap expansion remain allocated due to existing VMM technical debt (WP-07).
