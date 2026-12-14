// Aryntra OS - Limine-to-Kernel Boot Handoff Translation Layer (MS-02.1, MS-02.3)
// This is the ONLY translation unit permitted to include boot/limine.h.

#include "limine.h"
#include "../kernel/include/boot_info.hpp"

// Limine protocol requests, placed in the dedicated .limine_requests section
// so the bootloader can locate them in the final ELF image.
__attribute__((used, section(".limine_requests")))
static volatile LIMINE_BASE_REVISION(2);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_bootloader_info_request bootloader_info_req = {
    .id = LIMINE_BOOTLOADER_INFO_REQUEST,
    .revision = 0,
    .response = nullptr
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_req = {
    .id = LIMINE_HHDM_REQUEST,
    .revision = 0,
    .response = nullptr
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_req = {
    .id = LIMINE_MEMMAP_REQUEST,
    .revision = 0,
    .response = nullptr
};

__attribute__((used, section(".limine_requests_start")))
static volatile LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile LIMINE_REQUESTS_END_MARKER;

namespace {
aryntra::boot::MemoryRegion g_normalized_memmap[aryntra::boot::MAX_BOOT_MEMORY_REGIONS];

aryntra::boot::MemoryType convert_limine_type(uint64_t limine_type) {
    switch (limine_type) {
        case LIMINE_MEMMAP_USABLE:
            return aryntra::boot::MemoryType::Usable;
        case LIMINE_MEMMAP_RESERVED:
            return aryntra::boot::MemoryType::Reserved;
        case LIMINE_MEMMAP_ACPI_RECLAIMABLE:
            return aryntra::boot::MemoryType::AcpiReclaimable;
        case LIMINE_MEMMAP_ACPI_NVS:
            return aryntra::boot::MemoryType::AcpiNvs;
        case LIMINE_MEMMAP_BAD_MEMORY:
            return aryntra::boot::MemoryType::BadMemory;
        case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
            return aryntra::boot::MemoryType::BootloaderReclaimable;
        case LIMINE_MEMMAP_KERNEL_AND_MODULES:
            return aryntra::boot::MemoryType::KernelAndModules;
        case LIMINE_MEMMAP_FRAMEBUFFER:
            return aryntra::boot::MemoryType::Framebuffer;
        default:
            return aryntra::boot::MemoryType::Unknown;
    }
}
} // namespace

namespace aryntra::kernel {
[[noreturn]] void kernel_main(const aryntra::boot::BootInfo& boot_info);
}

extern "C" [[noreturn]] void aryntra_boot_handoff_entry(uint64_t stack_top) {
    aryntra::boot::BootInfo info{};
    info.handoff_received = true;
    info.base_revision_supported = (LIMINE_BASE_REVISION_SUPPORTED != 0);
    info.kernel_stack_top = stack_top;

    if (bootloader_info_req.response != nullptr) {
        info.bootloader_info_present = true;
        info.bootloader_name = bootloader_info_req.response->name;
        info.bootloader_version = bootloader_info_req.response->version;
    } else {
        info.bootloader_info_present = false;
        info.bootloader_name = "unknown";
        info.bootloader_version = "unknown";
    }

    if (hhdm_req.response != nullptr) {
        info.hhdm_present = true;
        info.hhdm_offset = hhdm_req.response->offset;
    } else {
        info.hhdm_present = false;
        info.hhdm_offset = 0;
    }

    if (memmap_req.response != nullptr &&
        memmap_req.response->entries != nullptr &&
        memmap_req.response->entry_count > 0) {
        info.memory_map_present = true;
        uint64_t count = memmap_req.response->entry_count;
        if (count > aryntra::boot::MAX_BOOT_MEMORY_REGIONS) {
            count = aryntra::boot::MAX_BOOT_MEMORY_REGIONS;
        }
        info.memory_map_entries = count;

        uint64_t usable_bytes = 0;
        for (uint64_t i = 0; i < count; ++i) {
            const volatile struct limine_memmap_entry* entry = memmap_req.response->entries[i];
            if (entry != nullptr) {
                g_normalized_memmap[i].base = entry->base;
                g_normalized_memmap[i].length = entry->length;
                g_normalized_memmap[i].type = convert_limine_type(entry->type);
                if (entry->type == LIMINE_MEMMAP_USABLE) {
                    usable_bytes += entry->length;
                }
            } else {
                g_normalized_memmap[i].base = 0;
                g_normalized_memmap[i].length = 0;
                g_normalized_memmap[i].type = aryntra::boot::MemoryType::Unknown;
            }
        }
        info.usable_memory_bytes = usable_bytes;
        info.memory_map = g_normalized_memmap;
    } else {
        info.memory_map_present = false;
        info.memory_map_entries = 0;
        info.usable_memory_bytes = 0;
        info.memory_map = nullptr;
    }

    aryntra::kernel::kernel_main(info);
}