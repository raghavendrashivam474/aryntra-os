// Aryntra OS - Bootloader-Independent Boot Information Contract (MS-02.1, MS-02.3)
// Isolates the kernel from bootloader-specific protocol structures (ADR-0002).

#ifndef ARYNTRA_KERNEL_BOOT_INFO_HPP
#define ARYNTRA_KERNEL_BOOT_INFO_HPP

#include <stdint.h>

namespace aryntra::boot {

enum class MemoryType : uint32_t {
    Usable = 0,
    Reserved = 1,
    AcpiReclaimable = 2,
    AcpiNvs = 3,
    BadMemory = 4,
    BootloaderReclaimable = 5,
    KernelAndModules = 6,
    Framebuffer = 7,
    Unknown = 8
};

struct MemoryRegion {
    uint64_t base;
    uint64_t length;
    MemoryType type;
};

constexpr uint64_t MAX_BOOT_MEMORY_REGIONS = 128;

struct BootInfo {
    bool handoff_received;
    bool base_revision_supported;
    bool bootloader_info_present;
    const char* bootloader_name;
    const char* bootloader_version;
    bool hhdm_present;
    uint64_t hhdm_offset;
    bool memory_map_present;
    uint64_t memory_map_entries;
    uint64_t usable_memory_bytes;
    uint64_t kernel_stack_top;
    const MemoryRegion* memory_map;
};

} // namespace aryntra::boot

#endif // ARYNTRA_KERNEL_BOOT_INFO_HPP