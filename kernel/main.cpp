// Aryntra OS - Early x86-64 Kernel Entry & Initialization Sequence (MS-02.1 - MS-03.2)
#include <stddef.h>
#include <stdint.h>
#include "include/boot_info.hpp"
#include "include/panic.hpp"
#include "include/serial.hpp"
#include "include/memory/physical_memory.hpp"
#include "include/memory/virtual_memory.hpp"
#include "include/memory/kernel_heap.hpp"
#include "include/arch/x86_64/interrupts.hpp"
#include "include/arch/x86_64/cpu.hpp"
#include "include/arch/x86_64/apic/local_apic.hpp"
#include "include/arch/x86_64/apic/io_apic.hpp"
#include "include/arch/x86_64/timer/lapic_timer.hpp"
#include "include/execution/registry.hpp"
#include "include/execution/context_switch_test.hpp"
#include "include/execution/scheduler_test.hpp"
#include "include/execution/preemption_test.hpp"

extern "C" int rust_runtime_prototype_add(int a, int b);

// Freestanding compiler runtime support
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
    aryntra::arch::x86_64::cpu::cpuid(0, 0, eax, ebx, ecx, edx);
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

    // 4. Runtime ABI check
    serial::write_line("[INIT] Kernel initialization started");
    int abi_check = rust_runtime_prototype_add(40, 2);
    if (abi_check != 42) {
        panic("RUNTIME_ABI", "Rust no_std runtime ABI verification failed");
    }
    serial::write_line("[INIT] Kernel initialization completed");
    serial::write_line("");

    // 5. Memory Subsystem Initialization (MS-02.3, MS-03.2)
    serial::write_line("[MEMORY] Memory subsystem initialization started");
    serial::write_line("");
    serial::write_line("[MEMORY] Memory map received");
    serial::write_line("[MEMORY] Memory regions classified");
    serial::write_line("[MEMORY] Protected regions identified");
    serial::write_line("");

    // 5a. Initialize Physical Memory Manager (PMM)
    auto& pmm = memory::PhysicalMemoryManager::instance();
    if (!pmm.initialize(boot_info)) {
        panic("PMM_INIT", "Physical Memory Manager initialization failed");
    }

    auto stats = pmm.statistics();
    serial::write_line("[PMM] Physical memory manager initialized");
    serial::write_line("[PMM] Frame size: 4096 bytes");
    serial::write_str("[PMM] Total frames: ");
    serial::write_u64(stats.total_frames);
    serial::write_line("");
    serial::write_str("[PMM] Usable frames: ");
    serial::write_u64(stats.usable_frames);
    serial::write_line("");
    serial::write_str("[PMM] Free frames: ");
    serial::write_u64(stats.free_frames);
    serial::write_line("");

    // Run PMM self-tests
    if (!pmm.run_self_test()) {
        panic("PMM_TEST", "Physical Memory Manager self-test failed");
    }
    serial::write_line("[PMM] Frame allocation test passed");
    serial::write_line("[PMM] Frame release test passed");
    serial::write_line("[PMM] Allocator integrity verified");
    serial::write_line("");

    // 5b. Initialize Virtual Memory Manager (VMM)
    auto& vmm = memory::VirtualMemoryManager::instance();
    if (!vmm.initialize(pmm)) {
        panic("VMM_INIT", "Virtual Memory Manager initialization failed");
    }
    serial::write_line("[VMM] Existing paging environment inspected");
    serial::write_line("[VMM] Paging mode: 4-Level x86-64 Paging (CR3 active)");
    serial::write_line("[VMM] HHDM information validated");

    // Inspect kernel mapping
    uint64_t kernel_test_phys = 0;
    if (!vmm.translate(0xFFFFFFFF80000000ULL, kernel_test_phys)) {
        panic("VMM_KERNEL_MAP", "Failed to translate higher-half kernel base mapping");
    }
    serial::write_line("[VMM] Kernel mapping inspection passed");

    // Run VMM self-tests
    if (!vmm.run_self_test()) {
        panic("VMM_TEST", "Virtual Memory Manager mapping self-test failed");
    }
    serial::write_line("[VMM] Test mapping created");
    serial::write_line("[VMM] Virtual-to-physical translation verified");
    serial::write_line("[VMM] Mapping integrity verified");
    serial::write_line("");

    // 5c. Initialize Kernel Heap & Dynamic Allocator (MS-03.2)
    serial::write_line("[HEAP] Kernel heap initialization started");
    auto& heap = memory::KernelHeap::instance();
    if (!heap.initialize(pmm, vmm)) {
        panic("HEAP_INIT", "Kernel Heap & Allocator initialization failed");
    }
    serial::write_line("[HEAP] Backing pages acquired");
    serial::write_line("[HEAP] Virtual mapping established");
    serial::write_line("[HEAP] Free-list allocator initialized");
    serial::write_line("[HEAP] Backing provider self-test passed");
    serial::write_line("[HEAP] Allocator self-tests passed");

    // Runtime allocation verification
    void* demo_ptr = heap.allocate(128);
    if (demo_ptr == nullptr) {
        panic("HEAP_DEMO", "Runtime heap allocation failed");
    }
    auto* demo_buf = static_cast<uint8_t*>(demo_ptr);
    demo_buf[0] = 0xDE;
    demo_buf[127] = 0xAD;
    if (demo_buf[0] != 0xDE || demo_buf[127] != 0xAD) {
        panic("HEAP_DEMO", "Runtime heap payload integrity check failed");
    }
    if (!heap.deallocate(demo_ptr)) {
        panic("HEAP_DEMO", "Runtime heap deallocation failed");
    }
    serial::write_line("[HEAP] Dynamic allocation demonstration verified");
    serial::write_line("");

    serial::write_line("[MEMORY] Memory subsystem initialization completed");
    serial::write_line("");

    // 6. CPU Descriptors & Exception Subsystem (MS-02.4)
    serial::write_line("[DESCRIPTORS] CPU descriptor subsystem initialization started");
    serial::write_line("");
    if (!arch::x86_64::initialize_descriptors()) {
        panic("DESCRIPTORS_INIT", "CPU descriptor subsystem initialization failed");
    }
    serial::write_line("");
    serial::write_line("[DESCRIPTORS] CPU descriptor subsystem initialization completed");
    serial::write_line("");

    // 7. Interrupt Subsystem & Hardware Timers (MS-03.1)
    serial::write_line("[INTERRUPTS] Hardware interrupt subsystem initialization started");
    serial::write_line("");

    // 7a. Local APIC Discovery & Initialization
    if (!arch::x86_64::apic::LocalApic::is_supported()) {
        panic("APIC_DETECT", "Local APIC not supported by CPU");
    }
    serial::write_line("[INTERRUPTS] Local APIC detected");

    auto& lapic = arch::x86_64::apic::LocalApic::instance();
    if (!lapic.initialize(vmm)) {
        panic("APIC_INIT", "Local APIC initialization failed");
    }
    serial::write_str("[INTERRUPTS] Local APIC ID: ");
    serial::write_u64(lapic.get_id());
    serial::write_str(" (Version: ");
    serial::write_hex64(lapic.get_version());
    serial::write_line(")");
    serial::write_line("[INTERRUPTS] Local APIC initialized");

    // 7b. I/O APIC Discovery & Routing Configuration
    auto& ioapic = arch::x86_64::apic::IoApic::instance();
    if (!ioapic.initialize(vmm)) {
        panic("IOAPIC_INIT", "I/O APIC initialization failed");
    }
    serial::write_str("[INTERRUPTS] I/O APIC ID: ");
    serial::write_u64(ioapic.get_id());
    serial::write_str(" (Max Redirection Entries: ");
    serial::write_u64(ioapic.get_max_redirection_entries());
    serial::write_line(")");
    serial::write_line("[INTERRUPTS] I/O APIC discovered");
    serial::write_line("[INTERRUPTS] IRQ routing configured");
    serial::write_line("[INTERRUPTS] Dispatcher initialized");

    // 7c. Local APIC Timer Configuration
    auto& timer = arch::x86_64::timer::LapicTimer::instance();
    if (!timer.initialize(lapic)) {
        panic("TIMER_INIT", "Local APIC Timer initialization failed");
    }
    serial::write_line("[TIMER] Local APIC timer configured");
    serial::write_line("[TIMER] Interrupt handler registered");

    // 7d. Controlled Hardware Interrupt Enablement (sti)
    serial::write_line("[INTERRUPTS] Enabling hardware interrupts (sti)");
    arch::x86_64::cpu::sti();
    serial::write_line("[INTERRUPTS] Interrupts enabled");
    serial::write_line("");

    // 7e. Observe periodic timer ticks outside ISR context
    serial::write_line("[TIMER] Observing periodic hardware timer ticks...");
    uint64_t last_observed_tick = 0;
    while (timer.get_ticks() < 5) {
        uint64_t current_ticks = timer.get_ticks();
        if (current_ticks > last_observed_tick) {
            last_observed_tick = current_ticks;
            serial::write_str("[TIMER] Tick count: ");
            serial::write_u64(last_observed_tick);
            serial::write_line("");
        }
        arch::x86_64::cpu::pause();
    }
        serial::write_line("[TIMER] Periodic timer delivery verified");
    serial::write_line("");

    // 8. Execution Subsystem Foundation Self-Tests (MS-03.3)
    auto& exec_registry = execution::ExecutionRegistry::instance();
    if (!exec_registry.initialize()) {
        panic("EXECMGR_INIT", "Execution registry initialization failed");
    }
    if (!exec_registry.run_self_test()) {
        panic("EXECMGR_TEST", "Execution subsystem self-test failed");
    }
    serial::write_line("");

    serial::write_line("[STATUS] Interrupt subsystem operational");
    serial::write_line("[STATUS] Timer infrastructure operational");
    serial::write_line("");

#ifdef ARYNTRA_TEST_CONTEXT_SWITCH
    execution::run_context_switch_test();
#endif
#ifdef ARYNTRA_TEST_SCHEDULER
    execution::run_scheduler_test();
#endif
#ifdef ARYNTRA_TEST_PREEMPTION
    execution::run_preemption_test();
#endif
#ifdef ARYNTRA_TEST_STACK_GUARD
    serial::write_line("[TEST] Deliberately triggering controlled Stack Guard Page Fault (#PF) at 0xFFFFB00000000FF8...");
    volatile uint64_t* guard_ptr = reinterpret_cast<volatile uint64_t*>(0xFFFFB00000000FF8ULL);
    *guard_ptr = 0xDEADBEEFCAFEBABEULL;
#endif

#ifdef ARYNTRA_TEST_PAGE_FAULT
    serial::write_line("[TEST] Deliberately triggering controlled Page Fault (#PF) at 0xFFFFDEADBEEF0000...");
    volatile uint64_t* bad_ptr = reinterpret_cast<volatile uint64_t*>(0xFFFFDEADBEEF0000ULL);
    *bad_ptr = 0xCAFEBABE13374242ULL;
#endif

    // 8. Report final operational status and enter safe halt state
    serial::write_line("[STATUS] Aryntra memory management operational");
    serial::write_line("[STATUS] Aryntra kernel heap operational");
    serial::write_line("[STATUS] Aryntra CPU descriptor subsystem operational");
    serial::write_line("[STATUS] No scheduler available");
    serial::write_line("[STATUS] System halted safely");
    halt_safe();
}

} // namespace aryntra::kernel

