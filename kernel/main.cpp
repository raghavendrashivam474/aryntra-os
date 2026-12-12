// Aryntra OS - Early x86-64 Kernel Entry & Initialization Sequence (MS-02.1)

#include <stddef.h>
#include <stdint.h>

#include "include/boot_info.hpp"
#include "include/panic.hpp"
#include "include/serial.hpp"

extern "C" int rust_runtime_prototype_add(int a, int b);

// Freestanding compiler runtime support: Clang reserves the right to emit
// calls to memset/memcpy/memmove/memcmp even in freestanding mode, so the
// kernel must provide its own definitions.

extern "C" void* memset(void* dest, int value, size_t count) {
    auto* d = static_cast<uint8_t*>(dest);
    for (size_t i = 0; i < count; ++i) {
        d[i] = static_cast<uint8_t>(value);
    }
    return dest;
}

extern "C" void* memcpy(void* dest, const void* src, size_t count) {
    auto* d = static_cast<uint8_t*>(dest);
    const auto* s = static_cast<const uint8_t*>(src);
    for (size_t i = 0; i < count; ++i) {
        d[i] = s[i];
    }
    return dest;
}

extern "C" void* memmove(void* dest, const void* src, size_t count) {
    auto* d = static_cast<uint8_t*>(dest);
    const auto* s = static_cast<const uint8_t*>(src);
    if (d < s) {
        for (size_t i = 0; i < count; ++i) {
            d[i] = s[i];
        }
    } else if (d > s) {
        for (size_t i = count; i > 0; --i) {
            d[i - 1] = s[i - 1];
        }
    }
    return dest;
}

extern "C" int memcmp(const void* lhs, const void* rhs, size_t count) {
    const auto* l = static_cast<const uint8_t*>(lhs);
    const auto* r = static_cast<const uint8_t*>(rhs);
    for (size_t i = 0; i < count; ++i) {
        if (l[i] != r[i]) {
            return (l[i] < r[i]) ? -1 : 1;
        }
    }
    return 0;
}

namespace {

void read_cpu_vendor(char out_vendor[13]) {
    uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;
    asm volatile("cpuid"
                 : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                 : "a"(0));
    memcpy(&out_vendor[0], &ebx, sizeof(ebx));
    memcpy(&out_vendor[4], &edx, sizeof(edx));
    memcpy(&out_vendor[8], &ecx, sizeof(ecx));
    out_vendor[12] = '\0';
}

void validate_boot_info(const aryntra::boot::BootInfo& info) {
    using aryntra::kernel::panic;

    if (!info.handoff_received) {
        panic("BOOT_HANDOFF", "Bootloader handoff flag was not set");
    }
    if (!info.base_revision_supported) {
        panic("BOOT_PROTOCOL", "Bootloader protocol base revision is unsupported");
    }
    if (info.kernel_stack_top == 0 || (info.kernel_stack_top & 0xF) != 0) {
        panic("KERNEL_STACK", "Kernel stack pointer is missing or not 16-byte aligned");
    }
    if (!info.hhdm_present || info.hhdm_offset == 0) {
        panic("BOOT_HHDM", "Higher-Half Direct Map (HHDM) response missing");
    }
    if (!info.memory_map_present || info.memory_map_entries == 0 || info.usable_memory_bytes == 0) {
        panic("BOOT_MEMMAP", "Physical memory map missing or contains zero usable RAM");
    }
}

} // namespace

namespace aryntra::kernel {

[[noreturn]] void kernel_main(const aryntra::boot::BootInfo& boot_info) {
    // 1. Initialize early COM1 serial diagnostics
    if (!serial::init()) {
        halt_safe();
    }

    serial::write_line("");
    serial::write_line("================================");
    serial::write_line("         ARYNTRA OS");
    serial::write_line("================================");
    serial::write_line("");

    serial::write_line("[INIT] Early diagnostics initialized");

    // 2. Confirm kernel entry and CPU architecture state
    serial::write_line("[KERNEL] Entry point reached");
    serial::write_line("[KERNEL] Architecture: x86_64");

    char cpu_vendor[13];
    read_cpu_vendor(cpu_vendor);
    serial::write_str("[KERNEL] CPU Vendor: ");
    serial::write_line(cpu_vendor);

    serial::write_str("[KERNEL] Owned stack top: ");
    serial::write_hex64(boot_info.kernel_stack_top);
    serial::write_line("");

    // 3. Validate bootloader handoff information
    serial::write_line("[BOOT] Bootloader handoff received");
    if (boot_info.bootloader_info_present) {
        serial::write_str("[BOOT] Bootloader: ");
        serial::write_str(boot_info.bootloader_name);
        serial::write_str(" ");
        serial::write_line(boot_info.bootloader_version);
    }
    serial::write_line("[BOOT] Boot information located");

    validate_boot_info(boot_info);

    serial::write_str("[BOOT] HHDM offset: ");
    serial::write_hex64(boot_info.hhdm_offset);
    serial::write_line("");

    serial::write_str("[BOOT] Memory map entries: ");
    serial::write_u64(boot_info.memory_map_entries);
    serial::write_str(" (Usable RAM: ");
    serial::write_u64(boot_info.usable_memory_bytes / (1024 * 1024));
    serial::write_line(" MiB)");
    serial::write_line("[BOOT] Boot information validated");
    serial::write_line("");

    // 4. Controlled early kernel initialization sequence
    serial::write_line("[INIT] Kernel initialization started");
    int abi_check = rust_runtime_prototype_add(40, 2);
    if (abi_check != 42) {
        panic("RUNTIME_ABI", "Rust no_std runtime ABI verification failed");
    }
    serial::write_line("[INIT] Kernel initialization completed");
    serial::write_line("");

    // 5. Report operational status and enter safe halt state
    serial::write_line("[STATUS] Aryntra kernel is operational");
    serial::write_line("[STATUS] No scheduler available");
    serial::write_line("[STATUS] System halted safely");

    halt_safe();
}

} // namespace aryntra::kernel