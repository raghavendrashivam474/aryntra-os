# Aryntra OS — MS-02.3 Known Limitations

**Milestone:** MS-02.3  
**Status:** Documented  

---

## 1. Physical Memory Manager Limitations

1. **Single Frame Allocator**: PMM currently allocates single 4 KiB frames via `allocate_frame()`. Contiguous multi-frame allocation (for DMA buffers or huge pages) will be implemented when needed by hardware drivers.
2. **Bootloader Reclaimable Memory**: Bootloader memory is preserved and not yet reclaimed for general allocation. Reclamation will be introduced after kernel runtime initialization is complete in subsequent milestones.
3. **Spinlock / Concurrency Protection**: Allocation operations currently assume single-threaded boot execution; spinlocks/atomic bitsets will be added when SMP is introduced.

---

## 2. Virtual Memory Manager Limitations

1. **Shared Bootloader Page Tables**: The VMM currently operates on the PML4 hierarchy inherited from Limine. Creation of independent, isolated per-process virtual address spaces is scheduled for user-space milestones.
2. **4 KiB Page Mappings**: Dynamic `map_page` only creates 4 KiB leaf page entries. Large pages (2 MiB / 1 GiB) created by Limine are inspected during translation but not dynamically created by `map_page`.
3. **Heap / `kmalloc` / `malloc`**: No dynamic kernel heap allocator is implemented in this sprint (explicitly out of scope per §5.2). Memory is managed at 4 KiB frame and page granularity.