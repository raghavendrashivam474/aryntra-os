// Aryntra OS - Task State Segment (TSS) Implementation (MS-02.4)

#include "../../include/arch/x86_64/tss.hpp"
#include "../../include/arch/x86_64/gdt.hpp"
#include "../../include/serial.hpp"

// External kernel boot stack declared in boot/entry.asm
extern "C" uint8_t kernel_boot_stack_top;

namespace aryntra::arch::x86_64 {

namespace {

// Dedicated, statically-reserved 16 KiB double-fault stack (16-byte aligned)
constexpr size_t DOUBLE_FAULT_STACK_SIZE = 16384; // 16 KiB
alignas(16) uint8_t g_double_fault_stack[DOUBLE_FAULT_STACK_SIZE];

inline void ltr(uint16_t selector) {
    asm volatile("ltr %0" : : "r"(selector));
}

} // namespace

TSSManager& TSSManager::instance() {
    static TSSManager s_instance;
    return s_instance;
}

uint64_t TSSManager::get_double_fault_stack_top() const {
    return reinterpret_cast<uint64_t>(&g_double_fault_stack[DOUBLE_FAULT_STACK_SIZE]);
}

void TSSManager::initialize() {
    // 1. Configure RSP0 from existing kernel stack symbol
    m_tss.rsp0 = reinterpret_cast<uint64_t>(&kernel_boot_stack_top);
    m_tss.rsp1 = 0;
    m_tss.rsp2 = 0;

    // 2. Configure IST1 for Double Fault (#DF) handler
    m_tss.ist[0] = get_double_fault_stack_top();

    // 3. Set I/O Map Base Address to disable I/O permissions bitmap
    m_tss.iomap_base = static_cast<uint16_t>(sizeof(TSS));

    // 4. Install TSS descriptor in GDT
    GDTManager::instance().set_tss_descriptor(
        reinterpret_cast<uint64_t>(&m_tss),
        sizeof(TSS) - 1
    );

    m_initialized = true;
}

void TSSManager::load() {
    ltr(TSS_SELECTOR);
}

} // namespace aryntra::arch::x86_64
