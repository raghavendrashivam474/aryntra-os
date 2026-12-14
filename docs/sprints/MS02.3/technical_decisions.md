# Aryntra OS — MS-02.3 Technical Decisions

**Milestone:** MS-02.3  
**Status:** Approved  

---

## TD-01: Normalized Boot Memory Map Contract

### Context
`boot/handoff.cpp` translated Limine memory structures into total bytes only. Kernel requires entry-by-entry region access without depending on `limine.h`.

### Decision
Define `MemoryRegion` and `MemoryType` in `kernel/include/boot_info.hpp` (or `memory_types.hpp`). `boot/handoff.cpp` populates a normalized array of up to 128 entries and passes `memory_map` pointer and `memory_map_entries` count in `BootInfo`.

---

## TD-02: Physical Memory Manager (Bitmap Allocator)

### Context
Need a deterministic, low-overhead frame allocator capable of tracking arbitrary physical address spans with holes.

### Decision
- Frame size: 4096 bytes (`4 KiB`).
- Bitmap tracking: 1 = unavailable/allocated, 0 = free.
- By default, all bits are initialized to 1 (unavailable).
- Only memory regions marked `Usable` are marked 0 (free).
- Kernel image range, boot stack, and the bitmap metadata itself are marked 1 (allocated).
- First-fit search with monotonic tracking pointer for efficient sequential allocation.

---

## TD-03: PMM Metadata Placement

### Context
Bitmap metadata must reside in physical RAM accessible through HHDM without corrupting other data.

### Decision
During PMM initialization, scan the usable regions to find the first usable region large enough to hold the bitmap. Place the bitmap at the start of that region and immediately mark those frames as allocated in the bitmap.

---

## TD-04: Virtual Memory Management Model

### Context
Need a VMM capable of:
1. Inspecting the bootloader's active page tables.
2. Translating canonical virtual addresses to physical addresses.
3. Safely mapping a page in an unmapped test region without disturbing existing mappings.

### Decision
- Inspect active PML4 from `CR3`.
- Access page tables via `HHDM_OFFSET + phys_addr`.
- `map_page(virt_addr, phys_addr, flags)` traverses PML4 -> PDPT -> PD -> PT:
  - If intermediate entry is not present, allocate a new frame from PMM, zero it out via HHDM, and insert entry with `PAGE_PRESENT | PAGE_WRITABLE`.
  - When target PT entry is reached, assign `phys_addr | flags` and issue `invlpg` on `virt_addr`.