// Aryntra OS - Physical Memory Manager (Bitmap Allocator) Implementation (MS-02.3)

#include "../include/memory/physical_memory.hpp"
#include "../include/serial.hpp"

// Linker boundary symbols
extern "C" uint8_t __kernel_start[];
extern "C" uint8_t __kernel_end[];

namespace aryntra::memory {

PhysicalMemoryManager& PhysicalMemoryManager::instance() {
    static PhysicalMemoryManager s_instance;
    return s_instance;
}

void PhysicalMemoryManager::set_bit(uint64_t frame_index) {
    if (frame_index < m_total_frames && m_bitmap != nullptr) {
        m_bitmap[frame_index / 8] |= static_cast<uint8_t>(1U << (frame_index % 8));
    }
}

void PhysicalMemoryManager::clear_bit(uint64_t frame_index) {
    if (frame_index < m_total_frames && m_bitmap != nullptr) {
        m_bitmap[frame_index / 8] &= static_cast<uint8_t>(~(1U << (frame_index % 8)));
    }
}

bool PhysicalMemoryManager::test_bit(uint64_t frame_index) const {
    if (frame_index >= m_total_frames || m_bitmap == nullptr) {
        return true; // Out of bounds is treated as allocated/unavailable
    }
    return (m_bitmap[frame_index / 8] & (1U << (frame_index % 8))) != 0;
}

void PhysicalMemoryManager::mark_region_allocated(uint64_t base, uint64_t length) {
    if (length == 0) return;
    uint64_t start_frame = base / PAGE_SIZE;
    uint64_t end_frame = align_up(base + length, PAGE_SIZE) / PAGE_SIZE;

    if (end_frame > m_total_frames) {
        end_frame = m_total_frames;
    }

    for (uint64_t f = start_frame; f < end_frame; ++f) {
        if (!test_bit(f)) {
            set_bit(f);
            if (m_free_frames > 0) m_free_frames--;
            m_allocated_frames++;
        }
    }
}

void PhysicalMemoryManager::mark_region_free(uint64_t base, uint64_t length) {
    if (length == 0) return;
    uint64_t start_frame = align_up(base, PAGE_SIZE) / PAGE_SIZE;
    uint64_t end_frame = (base + length) / PAGE_SIZE;

    if (end_frame > m_total_frames) {
        end_frame = m_total_frames;
    }

    for (uint64_t f = start_frame; f < end_frame; ++f) {
        if (test_bit(f)) {
            clear_bit(f);
            m_free_frames++;
            if (m_allocated_frames > 0) m_allocated_frames--;
        }
    }
}

void* PhysicalMemoryManager::phys_to_virt(uint64_t physical_address) const {
    if (m_hhdm_offset == 0) return nullptr;
    return reinterpret_cast<void*>(m_hhdm_offset + physical_address);
}

uint64_t PhysicalMemoryManager::virt_to_phys(const void* virtual_address) const {
    uint64_t vaddr = reinterpret_cast<uint64_t>(virtual_address);
    if (vaddr >= m_hhdm_offset) {
        return vaddr - m_hhdm_offset;
    }
    return 0;
}

bool PhysicalMemoryManager::initialize(const boot::BootInfo& boot_info) {
    if (!boot_info.memory_map_present || boot_info.memory_map == nullptr || boot_info.memory_map_entries == 0) {
        return false;
    }
    if (!boot_info.hhdm_present || boot_info.hhdm_offset == 0) {
        return false;
    }

    m_hhdm_offset = boot_info.hhdm_offset;

    // 1. Find the highest physical address to determine total frames
    uint64_t highest_address = 0;
    for (uint64_t i = 0; i < boot_info.memory_map_entries; ++i) {
        const auto& region = boot_info.memory_map[i];
        if (region.length > 0) {
            uint64_t top = region.base + region.length;
            if (top > highest_address) {
                highest_address = top;
            }
        }
    }

    if (highest_address == 0) {
        return false;
    }

    m_total_frames = align_up(highest_address, PAGE_SIZE) / PAGE_SIZE;
    uint64_t bitmap_size_bytes = align_up((m_total_frames + 7) / 8, PAGE_SIZE);

    // 2. Find a usable memory region with enough capacity to store the bitmap
    uint64_t bitmap_phys_addr = 0;
    bool found_bitmap_location = false;

    for (uint64_t i = 0; i < boot_info.memory_map_entries; ++i) {
        const auto& region = boot_info.memory_map[i];
        if (region.type == boot::MemoryType::Usable && region.length >= bitmap_size_bytes) {
            bitmap_phys_addr = region.base;
            found_bitmap_location = true;
            break;
        }
    }

    if (!found_bitmap_location || bitmap_phys_addr == 0) {
        return false;
    }

    m_bitmap = static_cast<uint8_t*>(phys_to_virt(bitmap_phys_addr));
    if (m_bitmap == nullptr) {
        return false;
    }

    // 3. Mark all frames as allocated (1 = unavailable/allocated by default)
    uint64_t bitmap_total_bytes = (m_total_frames + 7) / 8;
    for (uint64_t i = 0; i < bitmap_total_bytes; ++i) {
        m_bitmap[i] = 0xFF;
    }

    m_allocated_frames = m_total_frames;
    m_free_frames = 0;
    m_usable_frames = 0;

    // 4. Mark all Usable memory regions as free (0 = free)
    for (uint64_t i = 0; i < boot_info.memory_map_entries; ++i) {
        const auto& region = boot_info.memory_map[i];
        if (region.type == boot::MemoryType::Usable) {
            uint64_t frames = region.length / PAGE_SIZE;
            m_usable_frames += frames;
            mark_region_free(region.base, region.length);
        }
    }

    // 5. Protect the first physical page (0x0 - 0x1000) for real-mode IVT/BIOS integrity
    mark_region_allocated(0x0, PAGE_SIZE);

    // 6. Protect the PMM bitmap metadata itself
    mark_region_allocated(bitmap_phys_addr, bitmap_size_bytes);

    // 7. Protect kernel binary segments
    uint64_t kernel_virt_start = reinterpret_cast<uint64_t>(__kernel_start);
    uint64_t kernel_virt_end = reinterpret_cast<uint64_t>(__kernel_end);
    if (kernel_virt_end > kernel_virt_start) {
        // Kernel virtual base is 0xFFFFFFFF80000000, physical mapping typically starts around 0x100000 or from Limine load
        // Limine marks kernel memory with KernelAndModules type, but we explicitly ensure ELF bounds are protected
        for (uint64_t i = 0; i < boot_info.memory_map_entries; ++i) {
            const auto& region = boot_info.memory_map[i];
            if (region.type == boot::MemoryType::KernelAndModules) {
                mark_region_allocated(region.base, region.length);
            }
        }
    }

    // 8. Protect active kernel boot stack
    if (boot_info.kernel_stack_top > 0) {
        // 16 KiB boot stack
        uint64_t stack_base = boot_info.kernel_stack_top > 0x4000 ? (boot_info.kernel_stack_top - 0x4000) : 0;
        // If stack is mapped in higher-half direct map, translate to phys
        if (stack_base >= m_hhdm_offset) {
            mark_region_allocated(stack_base - m_hhdm_offset, 0x4000);
        }
    }

    m_last_search_frame = 0;
    m_initialized = true;
    return true;
}

bool PhysicalMemoryManager::allocate_frame(uint64_t& physical_address) {
    if (!m_initialized || m_free_frames == 0) {
        return false;
    }

    uint64_t start = m_last_search_frame;
    for (uint64_t i = 0; i < m_total_frames; ++i) {
        uint64_t f = (start + i) % m_total_frames;
        if (!test_bit(f)) {
            set_bit(f);
            m_free_frames--;
            m_allocated_frames++;
            m_last_search_frame = (f + 1) % m_total_frames;
            physical_address = f * PAGE_SIZE;
            return true;
        }
    }

    return false;
}

bool PhysicalMemoryManager::release_frame(uint64_t physical_address) {
    if (!m_initialized) {
        return false;
    }

    if (!is_aligned(physical_address, PAGE_SIZE)) {
        return false;
    }

    uint64_t frame_index = physical_address / PAGE_SIZE;
    if (frame_index >= m_total_frames) {
        return false;
    }

    if (!test_bit(frame_index)) {
        // Double-free detected (frame was already free)
        return false;
    }

    clear_bit(frame_index);
    m_free_frames++;
    if (m_allocated_frames > 0) {
        m_allocated_frames--;
    }
    return true;
}

bool PhysicalMemoryManager::is_frame_allocated(uint64_t physical_address) const {
    if (!m_initialized) return true;
    uint64_t frame_index = physical_address / PAGE_SIZE;
    return test_bit(frame_index);
}

MemoryStats PhysicalMemoryManager::statistics() const {
    MemoryStats stats{};
    stats.total_frames = m_total_frames;
    stats.usable_frames = m_usable_frames;
    stats.allocated_frames = m_allocated_frames;
    stats.free_frames = m_free_frames;
    stats.reserved_frames = (m_total_frames > m_usable_frames) ? (m_total_frames - m_usable_frames) : 0;
    return stats;
}

bool PhysicalMemoryManager::run_self_test() {
    if (!m_initialized) return false;

    // 1. Single frame allocate and release
    uint64_t frame1 = 0;
    if (!allocate_frame(frame1)) return false;
    if (!is_aligned(frame1, PAGE_SIZE)) return false;
    if (!is_frame_allocated(frame1)) return false;

    // 2. Allocate second frame and ensure no overlap
    uint64_t frame2 = 0;
    if (!allocate_frame(frame2)) return false;
    if (frame1 == frame2) return false;

    // 3. Release both frames
    if (!release_frame(frame1)) return false;
    if (!release_frame(frame2)) return false;

    // 4. Double release must fail
    if (release_frame(frame1)) return false;

    // 5. Misaligned release must fail
    if (release_frame(frame1 + 1)) return false;

    return true;
}

} // namespace aryntra::memory