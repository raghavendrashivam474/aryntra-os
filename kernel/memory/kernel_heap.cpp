// Aryntra OS - Kernel Heap & Dynamic Allocator Implementation (MS-03.2)
#include "../include/memory/kernel_heap.hpp"
#include "../include/serial.hpp"

namespace aryntra::memory {

namespace {

inline void zero_page(void* page) {
    auto* p = static_cast<uint64_t*>(page);
    for (size_t i = 0; i < PAGE_SIZE / sizeof(uint64_t); ++i) {
        p[i] = 0;
    }
}

inline bool is_power_of_two(size_t val) {
    return val != 0 && (val & (val - 1)) == 0;
}

} // namespace

KernelHeap& KernelHeap::instance() {
    static KernelHeap s_instance;
    return s_instance;
}

void KernelHeap::insert_free_node(HeapBlockHeader* header) {
    if (header == nullptr) return;
    auto* node = reinterpret_cast<FreeListNode*>(reinterpret_cast<uint8_t*>(header) + sizeof(HeapBlockHeader));
    node->next = m_free_list_head;
    node->prev = nullptr;

    if (m_free_list_head != nullptr) {
        m_free_list_head->prev = node;
    }
    m_free_list_head = node;
    m_free_blocks++;
    m_free_bytes += header->payload_size;
}

void KernelHeap::remove_free_node(HeapBlockHeader* header) {
    if (header == nullptr || m_free_blocks == 0) return;
    auto* node = reinterpret_cast<FreeListNode*>(reinterpret_cast<uint8_t*>(header) + sizeof(HeapBlockHeader));

    if (node->prev != nullptr) {
        node->prev->next = node->next;
    } else {
        m_free_list_head = node->next;
    }

    if (node->next != nullptr) {
        node->next->prev = node->prev;
    }

    node->next = nullptr;
    node->prev = nullptr;

    if (m_free_blocks > 0) m_free_blocks--;
    if (m_free_bytes >= header->payload_size) {
        m_free_bytes -= header->payload_size;
    } else {
        m_free_bytes = 0;
    }
}

void KernelHeap::initialize_region_blocks(HeapRegion* region) {
    if (region == nullptr || region->usable_size < sizeof(HeapBlockHeader)) return;

    auto* initial_header = reinterpret_cast<HeapBlockHeader*>(region->usable_start);
    initial_header->magic = HEAP_BLOCK_FREE_MAGIC;
    initial_header->flags = 0;
    initial_header->payload_size = region->usable_size - sizeof(HeapBlockHeader);
    initial_header->prev_physical_size = 0;
    initial_header->reserved = 0;

    insert_free_node(initial_header);
    m_total_bytes += initial_header->payload_size;
}

HeapRegion* KernelHeap::allocate_region(size_t minimum_bytes) {
    if (!m_initialized || m_pmm == nullptr || m_vmm == nullptr) {
        return nullptr;
    }

    // Region sizing: minimum_bytes is the required USABLE capacity.
    // Iteratively grow total_size in 2 MiB chunks until (total_size - metadata_pages * PAGE_SIZE) >= minimum_bytes.
    if (minimum_bytes == 0) {
        minimum_bytes = PAGE_SIZE;
    }
    if (minimum_bytes > (m_vaddr_ceiling - HEAP_VIRTUAL_BASE)) {
        return nullptr;
    }

    size_t total_size = align_up(minimum_bytes, HEAP_REGION_MIN_SIZE);
    if (total_size < HEAP_REGION_MIN_SIZE) {
        total_size = HEAP_REGION_MIN_SIZE;
    }

    while (true) {
        size_t candidate_pages = total_size / PAGE_SIZE;
        size_t meta_bytes = sizeof(HeapRegion) + (candidate_pages * sizeof(uint64_t));
        size_t candidate_meta_pages = align_up(meta_bytes, PAGE_SIZE) / PAGE_SIZE;
        if (total_size - (candidate_meta_pages * PAGE_SIZE) >= minimum_bytes) {
            break;
        }
        total_size += HEAP_REGION_MIN_SIZE;
    }

    if (m_current_vaddr + total_size > m_vaddr_ceiling) {
        return nullptr;
    }

    uint64_t vaddr_base = m_current_vaddr;

    uint64_t existing_phys = 0;
    if (m_vmm->translate(vaddr_base, existing_phys)) {
        return nullptr;
    }
    if (m_vmm->translate(vaddr_base + total_size - PAGE_SIZE, existing_phys)) {
        return nullptr;
    }

    size_t page_count = total_size / PAGE_SIZE;
    size_t metadata_bytes = sizeof(HeapRegion) + (page_count * sizeof(uint64_t));
    size_t metadata_pages = align_up(metadata_bytes, PAGE_SIZE) / PAGE_SIZE;

    if (metadata_pages >= page_count) {
        return nullptr;
    }

    uint64_t phys0 = 0;
    if (!m_pmm->allocate_frame(phys0)) {
        return nullptr;
    }

    if (!m_vmm->map_page(vaddr_base, phys0, PageFlags::WRITABLE)) {
        m_pmm->release_frame(phys0);
        return nullptr;
    }

    auto* region = reinterpret_cast<HeapRegion*>(vaddr_base);
    zero_page(region);
    region->frame_ledger()[0] = phys0;

    size_t mapped_count = 1;
    bool allocation_failed = false;

    for (size_t i = 1; i < page_count; ++i) {
        uint64_t page_vaddr = vaddr_base + (i * PAGE_SIZE);
        uint64_t page_phys = 0;

        if (!m_pmm->allocate_frame(page_phys)) {
            allocation_failed = true;
            break;
        }

        if (!m_vmm->map_page(page_vaddr, page_phys, PageFlags::WRITABLE)) {
            m_pmm->release_frame(page_phys);
            allocation_failed = true;
            break;
        }

        if (i < metadata_pages) {
            zero_page(reinterpret_cast<void*>(page_vaddr));
        }

        region->frame_ledger()[i] = page_phys;
        mapped_count++;
    }

    if (allocation_failed) {
        for (size_t i = mapped_count; i > 0; --i) {
            size_t idx = i - 1;
            uint64_t page_vaddr = vaddr_base + (idx * PAGE_SIZE);
            uint64_t page_phys = region->frame_ledger()[idx];

            m_vmm->unmap_page(page_vaddr);
            m_pmm->release_frame(page_phys);
        }
        return nullptr;
    }

    region->magic = HEAP_REGION_MAGIC;
    region->flags = 0;
    region->virtual_base = vaddr_base;
    region->total_size = total_size;
    region->metadata_pages = metadata_pages;
    region->page_count = page_count;
    region->usable_start = vaddr_base + (metadata_pages * PAGE_SIZE);
    region->usable_size = total_size - (metadata_pages * PAGE_SIZE);
    region->next = m_regions_head;

    m_regions_head = region;
    m_region_count++;
    m_current_vaddr += total_size;

    return region;
}

bool KernelHeap::release_region(HeapRegion* region) {
    if (!m_initialized || region == nullptr || region->magic != HEAP_REGION_MAGIC) {
        return false;
    }

    uint64_t vbase = region->virtual_base;
    size_t page_count = region->page_count;
    size_t metadata_pages = region->metadata_pages;

    if (m_regions_head == region) {
        m_regions_head = region->next;
    } else {
        HeapRegion* curr = m_regions_head;
        while (curr != nullptr && curr->next != region) {
            curr = curr->next;
        }
        if (curr != nullptr) {
            curr->next = region->next;
        }
    }

    if (m_region_count > 0) {
        m_region_count--;
    }

    for (size_t i = page_count; i > metadata_pages; --i) {
        size_t idx = i - 1;
        uint64_t page_vaddr = vbase + (idx * PAGE_SIZE);
        uint64_t page_phys = region->frame_ledger()[idx];

        m_vmm->unmap_page(page_vaddr);
        m_pmm->release_frame(page_phys);
    }

    constexpr size_t MAX_STACK_META_PAGES = 64;
    if (metadata_pages > MAX_STACK_META_PAGES) {
        return false;
    }

    uint64_t meta_phys[MAX_STACK_META_PAGES];
    for (size_t i = 0; i < metadata_pages; ++i) {
        meta_phys[i] = region->frame_ledger()[i];
    }

    region->magic = 0;

    for (size_t i = 0; i < metadata_pages; ++i) {
        uint64_t page_vaddr = vbase + (i * PAGE_SIZE);
        m_vmm->unmap_page(page_vaddr);
        m_pmm->release_frame(meta_phys[i]);
    }

    return true;
}

HeapBlockHeader* KernelHeap::find_first_fit(size_t required_payload, size_t alignment, size_t& out_padding) {
    FreeListNode* curr = m_free_list_head;

    while (curr != nullptr) {
        auto* header = reinterpret_cast<HeapBlockHeader*>(reinterpret_cast<uint8_t*>(curr) - sizeof(HeapBlockHeader));
        if (header->magic == HEAP_BLOCK_FREE_MAGIC && !header->is_allocated()) {
            uintptr_t raw_payload = reinterpret_cast<uintptr_t>(curr);
            uintptr_t aligned_payload = align_up(raw_payload, alignment);
            size_t padding = aligned_payload - raw_payload;

            if (header->payload_size >= required_payload + padding) {
                out_padding = padding;
                return header;
            }
        }
        curr = curr->next;
    }

    return nullptr;
}

void* KernelHeap::allocate(size_t size, size_t alignment) {
    if (!m_initialized || size == 0) {
        return nullptr;
    }

    if (size > (HEAP_VIRTUAL_CEILING - HEAP_VIRTUAL_BASE)) {
        return nullptr;
    }

    if (alignment == 0 || !is_power_of_two(alignment)) {
        return nullptr;
    }

    if (alignment < HEAP_MIN_ALIGNMENT) {
        alignment = HEAP_MIN_ALIGNMENT;
    }

    size_t aligned_size = align_up(size, HEAP_MIN_ALIGNMENT);
    if (aligned_size < sizeof(FreeListNode)) {
        aligned_size = sizeof(FreeListNode);
    }

    if (aligned_size + sizeof(HeapBlockHeader) < aligned_size) {
        return nullptr;
    }

    size_t padding = 0;
    HeapBlockHeader* block = find_first_fit(aligned_size, alignment, padding);

    if (block == nullptr) {
        size_t required_region = aligned_size + sizeof(HeapBlockHeader) + alignment;
        HeapRegion* new_reg = allocate_region(required_region);
        if (new_reg != nullptr) {
            initialize_region_blocks(new_reg);
            block = find_first_fit(aligned_size, alignment, padding);
        }
    }

    if (block == nullptr) {
        return nullptr;
    }

    remove_free_node(block);

    size_t total_allocated_payload = aligned_size + padding;
    size_t remainder = block->payload_size - total_allocated_payload;

    if (remainder >= sizeof(HeapBlockHeader) + sizeof(FreeListNode)) {
        block->payload_size = total_allocated_payload;

        auto* next_block = reinterpret_cast<HeapBlockHeader*>(
            reinterpret_cast<uint8_t*>(block) + sizeof(HeapBlockHeader) + total_allocated_payload
        );
        next_block->magic = HEAP_BLOCK_FREE_MAGIC;
        next_block->flags = 0;
        next_block->payload_size = remainder - sizeof(HeapBlockHeader);
        next_block->prev_physical_size = total_allocated_payload;
        next_block->reserved = 0;

        uint8_t* after_next = reinterpret_cast<uint8_t*>(next_block) + sizeof(HeapBlockHeader) + next_block->payload_size;
        for (HeapRegion* r = m_regions_head; r != nullptr; r = r->next) {
            uint8_t* region_begin = reinterpret_cast<uint8_t*>(r->usable_start);
            uint8_t* region_end   = reinterpret_cast<uint8_t*>(r->usable_start + r->usable_size);
            if (after_next >= region_begin && after_next < region_end) {
                auto* subsequent = reinterpret_cast<HeapBlockHeader*>(after_next);
                if (subsequent->magic == HEAP_BLOCK_ALLOC_MAGIC || subsequent->magic == HEAP_BLOCK_FREE_MAGIC) {
                    subsequent->prev_physical_size = next_block->payload_size;
                }
            }
        }

        insert_free_node(next_block);
    }

    block->mark_allocated();
    m_allocated_bytes += block->payload_size;
    m_allocated_blocks++;

    uint8_t* payload_start = reinterpret_cast<uint8_t*>(block) + sizeof(HeapBlockHeader) + padding;
    return payload_start;
}

bool KernelHeap::deallocate(void* ptr) {
    if (ptr == nullptr || !m_initialized) {
        return false;
    }

    uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
    if (!is_aligned(addr, HEAP_MIN_ALIGNMENT)) {
        return false;
    }

    HeapRegion* hosting_region = nullptr;
    for (HeapRegion* r = m_regions_head; r != nullptr; r = r->next) {
        if (addr >= r->usable_start && addr < (r->usable_start + r->usable_size)) {
            hosting_region = r;
            break;
        }
    }

    if (hosting_region == nullptr) {
        return false;
    }

    auto* header = reinterpret_cast<HeapBlockHeader*>(addr - sizeof(HeapBlockHeader));

    if (header->magic != HEAP_BLOCK_ALLOC_MAGIC) {
        bool found = false;
        for (size_t offset = sizeof(HeapBlockHeader); offset <= (2 * PAGE_SIZE); offset += HEAP_MIN_ALIGNMENT) {
            if (addr < hosting_region->usable_start + offset) break;
            auto* candidate = reinterpret_cast<HeapBlockHeader*>(addr - offset);
            if (candidate->magic == HEAP_BLOCK_ALLOC_MAGIC && candidate->is_allocated()) {
                uint8_t* payload_limit = reinterpret_cast<uint8_t*>(candidate) + sizeof(HeapBlockHeader) + candidate->payload_size;
                if (reinterpret_cast<uint8_t*>(ptr) < payload_limit) {
                    header = candidate;
                    found = true;
                    break;
                }
            }
        }
        if (!found) return false;
    }

    if (!header->is_allocated() || header->magic != HEAP_BLOCK_ALLOC_MAGIC) {
        return false;
    }

    header->mark_free();
    if (m_allocated_bytes >= header->payload_size) {
        m_allocated_bytes -= header->payload_size;
    } else {
        m_allocated_bytes = 0;
    }
    if (m_allocated_blocks > 0) m_allocated_blocks--;

    uint8_t* region_start = reinterpret_cast<uint8_t*>(hosting_region->usable_start);
    uint8_t* region_end   = region_start + hosting_region->usable_size;

    // 1. Forward Coalescing
    uint8_t* next_raw = reinterpret_cast<uint8_t*>(header) + sizeof(HeapBlockHeader) + header->payload_size;
    if (next_raw < region_end) {
        auto* next_header = reinterpret_cast<HeapBlockHeader*>(next_raw);
        if (next_header->magic == HEAP_BLOCK_FREE_MAGIC && !next_header->is_allocated()) {
            remove_free_node(next_header);
            header->payload_size += sizeof(HeapBlockHeader) + next_header->payload_size;

            uint8_t* after_next = reinterpret_cast<uint8_t*>(header) + sizeof(HeapBlockHeader) + header->payload_size;
            if (after_next < region_end) {
                auto* subsequent = reinterpret_cast<HeapBlockHeader*>(after_next);
                if (subsequent->magic == HEAP_BLOCK_ALLOC_MAGIC || subsequent->magic == HEAP_BLOCK_FREE_MAGIC) {
                    subsequent->prev_physical_size = header->payload_size;
                }
            }
        }
    }

    // 2. Backward Coalescing
    if (header->prev_physical_size > 0) {
        uint8_t* prev_raw = reinterpret_cast<uint8_t*>(header) - header->prev_physical_size - sizeof(HeapBlockHeader);
        if (prev_raw >= region_start) {
            auto* prev_header = reinterpret_cast<HeapBlockHeader*>(prev_raw);
            if (prev_header->magic == HEAP_BLOCK_FREE_MAGIC && !prev_header->is_allocated()) {
                remove_free_node(prev_header);
                prev_header->payload_size += sizeof(HeapBlockHeader) + header->payload_size;

                uint8_t* after_header = reinterpret_cast<uint8_t*>(prev_header) + sizeof(HeapBlockHeader) + prev_header->payload_size;
                if (after_header < region_end) {
                    auto* subsequent = reinterpret_cast<HeapBlockHeader*>(after_header);
                    if (subsequent->magic == HEAP_BLOCK_ALLOC_MAGIC || subsequent->magic == HEAP_BLOCK_FREE_MAGIC) {
                        subsequent->prev_physical_size = prev_header->payload_size;
                    }
                }
                header = prev_header;
            }
        }
    }

    insert_free_node(header);
    return true;
}

bool KernelHeap::run_backing_self_test() {
    if (!m_initialized || m_pmm == nullptr || m_vmm == nullptr) {
        return false;
    }

    HeapRegion* test_reg = allocate_region(HEAP_REGION_MIN_SIZE);
    if (test_reg == nullptr) {
        return false;
    }

    if (test_reg->magic != HEAP_REGION_MAGIC || test_reg->page_count < 512 || test_reg->usable_size < (HEAP_REGION_MIN_SIZE / 2)) {
        release_region(test_reg);
        return false;
    }

    volatile uint64_t* start_ptr = reinterpret_cast<volatile uint64_t*>(test_reg->usable_start);
    volatile uint64_t* mid_ptr   = reinterpret_cast<volatile uint64_t*>(test_reg->usable_start + (test_reg->usable_size / 2));
    volatile uint64_t* end_ptr   = reinterpret_cast<volatile uint64_t*>(test_reg->usable_start + test_reg->usable_size - sizeof(uint64_t));

    constexpr uint64_t PATTERN_START = 0x1122334455667788ULL;
    constexpr uint64_t PATTERN_MID   = 0xAABBCCDDEEFF0011ULL;
    constexpr uint64_t PATTERN_END   = 0xCAFEBABEDEADBEEFULL;

    *start_ptr = PATTERN_START;
    *mid_ptr   = PATTERN_MID;
    *end_ptr   = PATTERN_END;

    if (*start_ptr != PATTERN_START || *mid_ptr != PATTERN_MID || *end_ptr != PATTERN_END) {
        release_region(test_reg);
        return false;
    }

    uint64_t trans_phys = 0;
    if (!m_vmm->translate(test_reg->virtual_base, trans_phys) || trans_phys != test_reg->frame_ledger()[0]) {
        release_region(test_reg);
        return false;
    }

    uint64_t test_usable = test_reg->usable_start;
    if (!release_region(test_reg)) {
        return false;
    }

    if (m_vmm->translate(test_usable, trans_phys)) {
        return false;
    }

    return true;
}

bool KernelHeap::run_allocator_self_test() {
    if (!m_initialized) return false;

    // Test 1: Zero-byte allocation returns nullptr
    if (allocate(0) != nullptr) return false;

    // Test 2: Invalid alignment (non-power-of-two) returns nullptr
    if (allocate(64, 15) != nullptr) return false;

    // Test 2b: Requests exceeding virtual ceiling fail safely
    if (allocate((HEAP_VIRTUAL_CEILING - HEAP_VIRTUAL_BASE) + 1) != nullptr) return false;

    // Test 3: Basic variable-sized allocations
    void* p1 = allocate(32);
    void* p2 = allocate(256);
    void* p3 = allocate(1024);

    if (p1 == nullptr || p2 == nullptr || p3 == nullptr) return false;
    if (!is_aligned(reinterpret_cast<uintptr_t>(p1), HEAP_MIN_ALIGNMENT)) return false;
    if (!is_aligned(reinterpret_cast<uintptr_t>(p2), HEAP_MIN_ALIGNMENT)) return false;
    if (!is_aligned(reinterpret_cast<uintptr_t>(p3), HEAP_MIN_ALIGNMENT)) return false;

    if (p1 == p2 || p2 == p3 || p1 == p3) return false;

    auto* u1 = static_cast<uint8_t*>(p1);
    auto* u2 = static_cast<uint8_t*>(p2);
    auto* u3 = static_cast<uint8_t*>(p3);

    for (size_t i = 0; i < 32; ++i) u1[i] = static_cast<uint8_t>(0xAA + i);
    for (size_t i = 0; i < 256; ++i) u2[i] = static_cast<uint8_t>(0xBB + i);
    for (size_t i = 0; i < 1024; ++i) u3[i] = static_cast<uint8_t>(0xCC + (i & 0xFF));

    for (size_t i = 0; i < 32; ++i) if (u1[i] != static_cast<uint8_t>(0xAA + i)) return false;
    for (size_t i = 0; i < 256; ++i) if (u2[i] != static_cast<uint8_t>(0xBB + i)) return false;
    for (size_t i = 0; i < 1024; ++i) if (u3[i] != static_cast<uint8_t>(0xCC + (i & 0xFF))) return false;

    // Test 4: Custom alignment allocation
    void* p_align = allocate(128, 256);
    if (p_align == nullptr || !is_aligned(reinterpret_cast<uintptr_t>(p_align), 256)) return false;

    // Test 5: Deallocation and double-free detection
    if (!deallocate(p2)) return false;
    if (deallocate(p2)) return false;

    void* p2_realloc = allocate(200);
    if (p2_realloc == nullptr) return false;

    if (!deallocate(p1)) return false;
    if (!deallocate(p2_realloc)) return false;
    if (!deallocate(p3)) return false;
    if (!deallocate(p_align)) return false;

    // Test 6: Coalescing verification
    void* cA = allocate(128);
    void* cB = allocate(128);
    void* cC = allocate(128);
    if (cA == nullptr || cB == nullptr || cC == nullptr) return false;

    if (!deallocate(cB)) return false;
    if (!deallocate(cA)) return false;
    if (!deallocate(cC)) return false;

    void* cLarge = allocate(300);
    if (cLarge == nullptr) return false;
    if (!deallocate(cLarge)) return false;

    return true;
}

bool KernelHeap::initialize(PhysicalMemoryManager& pmm, VirtualMemoryManager& vmm) {
    m_pmm = &pmm;
    m_vmm = &vmm;
    m_current_vaddr = HEAP_VIRTUAL_BASE;
    m_vaddr_ceiling = HEAP_VIRTUAL_CEILING;
    m_regions_head = nullptr;
    m_free_list_head = nullptr;
    m_total_bytes = 0;
    m_allocated_bytes = 0;
    m_free_bytes = 0;
    m_free_blocks = 0;
    m_allocated_blocks = 0;
    m_region_count = 0;
    m_initialized = true;

    if (!run_backing_self_test()) {
        m_initialized = false;
        return false;
    }

    HeapRegion* initial_reg = allocate_region(HEAP_REGION_MIN_SIZE);
    if (initial_reg == nullptr) {
        m_initialized = false;
        return false;
    }

    initialize_region_blocks(initial_reg);

    if (!run_allocator_self_test()) {
        m_initialized = false;
        return false;
    }

    return true;
}

HeapStats KernelHeap::statistics() const {
    HeapStats stats;
    stats.total_bytes = m_total_bytes;
    stats.allocated_bytes = m_allocated_bytes;
    stats.free_bytes = m_free_bytes;
    stats.free_blocks = m_free_blocks;
    stats.allocated_blocks = m_allocated_blocks;
    stats.region_count = m_region_count;

    size_t largest = 0;
    for (FreeListNode* curr = m_free_list_head; curr != nullptr; curr = curr->next) {
        auto* header = reinterpret_cast<HeapBlockHeader*>(reinterpret_cast<uint8_t*>(curr) - sizeof(HeapBlockHeader));
        if (header->magic == HEAP_BLOCK_FREE_MAGIC && header->payload_size > largest) {
            largest = header->payload_size;
        }
    }
    stats.largest_free_block = largest;
    return stats;
}

void* kmalloc(size_t size) {
    return KernelHeap::instance().allocate(size);
}

void* kmalloc_aligned(size_t size, size_t alignment) {
    return KernelHeap::instance().allocate(size, alignment);
}

void kfree(void* ptr) {
    KernelHeap::instance().deallocate(ptr);
}

} // namespace aryntra::memory
