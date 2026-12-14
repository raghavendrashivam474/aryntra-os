// Aryntra OS - Physical Memory Manager (PMM) Contract (MS-02.3)

#ifndef ARYNTRA_KERNEL_PHYSICAL_MEMORY_HPP
#define ARYNTRA_KERNEL_PHYSICAL_MEMORY_HPP

#include <stdint.h>
#include <stddef.h>
#include "../boot_info.hpp"
#include "memory_types.hpp"

namespace aryntra::memory {

class PhysicalMemoryManager {
public:
    static PhysicalMemoryManager& instance();

    bool initialize(const boot::BootInfo& boot_info);

    bool allocate_frame(uint64_t& physical_address);
    bool release_frame(uint64_t physical_address);

    bool is_frame_allocated(uint64_t physical_address) const;
    bool is_initialized() const { return m_initialized; }

    MemoryStats statistics() const;

    uint64_t hhdm_offset() const { return m_hhdm_offset; }
    void* phys_to_virt(uint64_t physical_address) const;
    uint64_t virt_to_phys(const void* virtual_address) const;

    bool run_self_test();

private:
    PhysicalMemoryManager() = default;

    void set_bit(uint64_t frame_index);
    void clear_bit(uint64_t frame_index);
    bool test_bit(uint64_t frame_index) const;

    void mark_region_allocated(uint64_t base, uint64_t length);
    void mark_region_free(uint64_t base, uint64_t length);

    uint8_t* m_bitmap{nullptr};
    uint64_t m_total_frames{0};
    uint64_t m_usable_frames{0};
    uint64_t m_allocated_frames{0};
    uint64_t m_free_frames{0};
    uint64_t m_last_search_frame{0};
    uint64_t m_hhdm_offset{0};
    bool     m_initialized{false};
};

} // namespace aryntra::memory

#endif // ARYNTRA_KERNEL_PHYSICAL_MEMORY_HPP