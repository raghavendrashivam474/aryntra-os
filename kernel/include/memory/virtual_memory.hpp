// Aryntra OS - Virtual Memory Manager (VMM) Contract (MS-02.3)

#ifndef ARYNTRA_KERNEL_VIRTUAL_MEMORY_HPP
#define ARYNTRA_KERNEL_VIRTUAL_MEMORY_HPP

#include <stdint.h>
#include <stddef.h>
#include "memory_types.hpp"
#include "physical_memory.hpp"

namespace aryntra::memory {

class VirtualMemoryManager {
public:
    static VirtualMemoryManager& instance();

    bool initialize(PhysicalMemoryManager& pmm);

    bool translate(uint64_t virtual_address, uint64_t& physical_address) const;

    bool map_page(uint64_t virtual_address, uint64_t physical_address, uint64_t flags);
    bool unmap_page(uint64_t virtual_address);

    uint64_t get_active_cr3() const;
    bool is_initialized() const { return m_initialized; }

    bool run_self_test();

private:
    VirtualMemoryManager() = default;

    inline uint64_t pml4_index(uint64_t vaddr) const { return (vaddr >> 39) & 0x1FF; }
    inline uint64_t pdpt_index(uint64_t vaddr) const { return (vaddr >> 30) & 0x1FF; }
    inline uint64_t pd_index(uint64_t vaddr) const   { return (vaddr >> 21) & 0x1FF; }
    inline uint64_t pt_index(uint64_t vaddr) const   { return (vaddr >> 12) & 0x1FF; }

    static inline void invlpg(uint64_t vaddr) {
        asm volatile("invlpg (%0)" : : "r"(vaddr) : "memory");
    }

    static inline bool is_canonical(uint64_t vaddr) {
        uint64_t sign_bits = vaddr >> 47;
        return (sign_bits == 0) || (sign_bits == 0x1FFFF);
    }

    uint64_t* get_table_ptr(uint64_t phys_addr) const;

    PhysicalMemoryManager* m_pmm{nullptr};
    uint64_t m_pml4_phys{0};
    uint64_t* m_pml4_virt{nullptr};
    bool m_initialized{false};
};

} // namespace aryntra::memory

#endif // ARYNTRA_KERNEL_VIRTUAL_MEMORY_HPP