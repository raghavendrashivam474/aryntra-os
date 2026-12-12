// Aryntra OS - Bootloader-Independent Boot Information Contract (MS-02.1)
// Isolates the kernel from bootloader-specific protocol structures (ADR-0002).

#ifndef ARYNTRA_KERNEL_BOOT_INFO_HPP
#define ARYNTRA_KERNEL_BOOT_INFO_HPP

#include <stdint.h>

namespace aryntra::boot {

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
};

} // namespace aryntra::boot

#endif // ARYNTRA_KERNEL_BOOT_INFO_HPP
