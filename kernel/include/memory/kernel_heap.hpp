// Aryntra OS - Kernel Heap & Dynamic Allocator Contract (MS-03.2 / ADR-0004)
#ifndef ARYNTRA_KERNEL_HEAP_HPP
#define ARYNTRA_KERNEL_HEAP_HPP

#include <stdint.h>
#include <stddef.h>
#include "memory_types.hpp"
#include "physical_memory.hpp"
#include "virtual_memory.hpp"

namespace aryntra::memory {

// Canonical virtual address space reservation for kernel heap (PML4 Index 320)
constexpr uint64_t HEAP_VIRTUAL_BASE    = 0xFFFFA00000000000ULL;
constexpr uint64_t HEAP_VIRTUAL_CEILING = 0xFFFFA00040000000ULL; // 1 GiB reservation ceiling
constexpr uint64_t HEAP_REGION_MIN_SIZE = 2 * 1024 * 1024;      // 2 MiB minimum region increment
constexpr uint32_t HEAP_REGION_MAGIC    = 0x41524852;            // "ARHR" (Aryntra Heap Region)

// Boundary-tag block constants
constexpr uint32_t HEAP_BLOCK_ALLOC_MAGIC = 0x41525948;          // "ARYH" (Allocated Block)
constexpr uint32_t HEAP_BLOCK_FREE_MAGIC  = 0x46524545;          // "FREE" (Free Block)
constexpr uint32_t HEAP_BLOCK_FLAG_ALLOC  = 1U << 0;             // Bit 0 = Allocated
constexpr size_t   HEAP_MIN_ALIGNMENT     = 16;                  // Minimum 16-byte alignment

struct HeapStats {
    size_t total_bytes{0};
    size_t allocated_bytes{0};
    size_t free_bytes{0};
    size_t free_blocks{0};
    size_t allocated_blocks{0};
    size_t largest_free_block{0};
    size_t region_count{0};
};

// Intrusive Boundary-Tag Block Header (32 bytes, 16-byte aligned)
struct alignas(16) HeapBlockHeader {
    uint32_t magic;              // HEAP_BLOCK_ALLOC_MAGIC or HEAP_BLOCK_FREE_MAGIC
    uint32_t flags;              // HEAP_BLOCK_FLAG_ALLOC or 0
    uint64_t payload_size;       // Usable byte count following this header
    uint64_t prev_physical_size; // Payload size of physically preceding block (0 if first in region)
    uint64_t reserved;           // Reserved padding maintaining 32-byte header size

    bool is_allocated() const { return (flags & HEAP_BLOCK_FLAG_ALLOC) != 0; }
    void mark_allocated() {
        magic = HEAP_BLOCK_ALLOC_MAGIC;
        flags |= HEAP_BLOCK_FLAG_ALLOC;
    }
    void mark_free() {
        magic = HEAP_BLOCK_FREE_MAGIC;
        flags &= ~HEAP_BLOCK_FLAG_ALLOC;
    }
};

static_assert(sizeof(HeapBlockHeader) == 32, "HeapBlockHeader must be exactly 32 bytes");

// Free list pointer overlay (resides inside payload area of free blocks)
struct FreeListNode {
    FreeListNode* next{nullptr};
    FreeListNode* prev{nullptr};
};

constexpr size_t HEAP_MIN_BLOCK_SIZE = sizeof(HeapBlockHeader) + sizeof(FreeListNode); // 48 bytes

// Layer 1: Managed Heap Region Header
struct HeapRegion {
    uint32_t    magic;           // HEAP_REGION_MAGIC
    uint32_t    flags;           // Reserved flags
    uint64_t    virtual_base;    // Virtual start address of this region
    uint64_t    total_size;      // Total bytes spanned by this region
    uint64_t    usable_start;    // First virtual address usable for heap blocks
    uint64_t    usable_size;     // Usable payload capacity in bytes
    uint64_t    page_count;      // Total 4 KiB pages backing this region
    uint64_t    metadata_pages;  // Pages dedicated to HeapRegion + frame ledger
    HeapRegion* next;            // Next region in active region list

    uint64_t* frame_ledger() {
        return reinterpret_cast<uint64_t*>(reinterpret_cast<uint8_t*>(this) + sizeof(HeapRegion));
    }
    const uint64_t* frame_ledger() const {
        return reinterpret_cast<const uint64_t*>(reinterpret_cast<const uint8_t*>(this) + sizeof(HeapRegion));
    }
};

class KernelHeap {
public:
    static KernelHeap& instance();

    // Subsystem lifecycle
    bool initialize(PhysicalMemoryManager& pmm, VirtualMemoryManager& vmm);
    bool is_initialized() const { return m_initialized; }

    // Layer 1: Backing Region Management
    HeapRegion* allocate_region(size_t minimum_bytes);
    bool release_region(HeapRegion* region);

    // Layer 2: Public Allocation & Deallocation API
    void* allocate(size_t size, size_t alignment = HEAP_MIN_ALIGNMENT);
    bool deallocate(void* ptr);

    // Subsystem diagnostics & self-tests
    HeapStats statistics() const;
    bool run_backing_self_test();
    bool run_allocator_self_test();

private:
    KernelHeap() = default;

    // Free list management
    void insert_free_node(HeapBlockHeader* header);
    void remove_free_node(HeapBlockHeader* header);
    HeapBlockHeader* find_first_fit(size_t required_payload, size_t alignment, size_t& out_padding);
    void initialize_region_blocks(HeapRegion* region);

    PhysicalMemoryManager* m_pmm{nullptr};
    VirtualMemoryManager*  m_vmm{nullptr};

    uint64_t         m_current_vaddr{HEAP_VIRTUAL_BASE};
    uint64_t         m_vaddr_ceiling{HEAP_VIRTUAL_CEILING};
    HeapRegion*      m_regions_head{nullptr};
    FreeListNode*    m_free_list_head{nullptr};

    size_t m_total_bytes{0};
    size_t m_allocated_bytes{0};
    size_t m_free_bytes{0};
    size_t m_free_blocks{0};
    size_t m_allocated_blocks{0};
    size_t m_region_count{0};
    bool   m_initialized{false};
};

// C-style convenience wrappers
void* kmalloc(size_t size);
void* kmalloc_aligned(size_t size, size_t alignment);
void  kfree(void* ptr);

} // namespace aryntra::memory

#endif // ARYNTRA_KERNEL_HEAP_HPP
