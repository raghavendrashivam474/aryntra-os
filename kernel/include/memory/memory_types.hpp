// Aryntra OS - Memory Subsystem Common Types and Constants (MS-02.3)

#ifndef ARYNTRA_KERNEL_MEMORY_TYPES_HPP
#define ARYNTRA_KERNEL_MEMORY_TYPES_HPP

#include <stdint.h>
#include <stddef.h>

namespace aryntra::memory {

constexpr uint64_t PAGE_SIZE = 4096;
constexpr uint64_t PAGE_MASK = PAGE_SIZE - 1;

constexpr inline uint64_t align_down(uint64_t addr, uint64_t alignment = PAGE_SIZE) {
    return addr & ~(alignment - 1);
}

constexpr inline uint64_t align_up(uint64_t addr, uint64_t alignment = PAGE_SIZE) {
    return (addr + alignment - 1) & ~(alignment - 1);
}

constexpr inline bool is_aligned(uint64_t addr, uint64_t alignment = PAGE_SIZE) {
    return (addr & (alignment - 1)) == 0;
}

struct MemoryStats {
    uint64_t total_frames;
    uint64_t usable_frames;
    uint64_t allocated_frames;
    uint64_t free_frames;
    uint64_t reserved_frames;
};

// Page Table Flags (x86-64 standard 4-level paging)
namespace PageFlags {
    constexpr uint64_t PRESENT        = 1ULL << 0;
    constexpr uint64_t WRITABLE       = 1ULL << 1;
    constexpr uint64_t USER           = 1ULL << 2;
    constexpr uint64_t WRITE_THROUGH  = 1ULL << 3;
    constexpr uint64_t NO_CACHE       = 1ULL << 4;
    constexpr uint64_t ACCESSED       = 1ULL << 5;
    constexpr uint64_t DIRTY          = 1ULL << 6;
    constexpr uint64_t HUGE_PAGE      = 1ULL << 7;
    constexpr uint64_t GLOBAL         = 1ULL << 8;
    constexpr uint64_t NO_EXECUTE     = 1ULL << 63;
}

} // namespace aryntra::memory

#endif // ARYNTRA_KERNEL_MEMORY_TYPES_HPP