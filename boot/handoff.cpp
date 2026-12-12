// Aryntra OS - Limine-to-Kernel Boot Handoff Translation Layer (MS-02.1)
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
        info.memory_map_entries = memmap_req.response->entry_count;

        uint64_t usable_bytes = 0;
        for (uint64_t i = 0; i < memmap_req.response->entry_count; ++i) {
            const volatile struct limine_memmap_entry* entry = memmap_req.response->entries[i];
            if (entry != nullptr && entry->type == LIMINE_MEMMAP_USABLE) {
                usable_bytes += entry->length;
            }
        }
        info.usable_memory_bytes = usable_bytes;
    } else {
        info.memory_map_present = false;
        info.memory_map_entries = 0;
        info.usable_memory_bytes = 0;
    }

    aryntra::kernel::kernel_main(info);
}