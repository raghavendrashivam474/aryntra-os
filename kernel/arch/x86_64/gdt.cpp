// Aryntra OS - Global Descriptor Table (GDT) Implementation (MS-02.4)

#include "../../include/arch/x86_64/gdt.hpp"
#include "../../include/serial.hpp"

namespace aryntra::arch::x86_64 {

namespace {

// Low-level GDT and segment reload routines
inline void lgdt(const GDTPointer* gdtr) {
    asm volatile("lgdt (%0)" : : "r"(gdtr) : "memory");
}

inline void reload_segments() {
    // 1. Reload CS via far return
    asm volatile(
        "pushq %[code_sel]\n\t"
        "leaq 1f(%%rip), %%rax\n\t"
        "pushq %%rax\n\t"
        "lretq\n\t"
        "1:\n\t"
        "mov %[data_sel], %%ax\n\t"
        "mov %%ax, %%ds\n\t"
        "mov %%ax, %%es\n\t"
        "mov %%ax, %%ss\n\t"
        "xor %%ax, %%ax\n\t"
        "mov %%ax, %%fs\n\t"
        "mov %%ax, %%gs\n\t"
        :
        : [code_sel] "i"(KERNEL_CODE_SELECTOR),
          [data_sel] "r"(KERNEL_DATA_SELECTOR)
        : "rax", "memory"
    );
}

} // namespace

GDTManager& GDTManager::instance() {
    static GDTManager s_instance;
    return s_instance;
}

void GDTManager::initialize() {
    // Slot 0 (0x00): Null Descriptor
    m_entries[0] = 0x0000000000000000ULL;

    // Slot 1 (0x08): Kernel 64-bit Code Segment
    // Base = 0, Limit = 0xFFFFF, Type = 0xA (Execute/Read), S = 1, DPL = 0, P = 1, L = 1, D = 0, G = 1
    m_entries[1] = 0x00AF9A000000FFFFULL;

    // Slot 2 (0x10): Kernel 64-bit Data Segment
    // Base = 0, Limit = 0xFFFFF, Type = 0x2 (Read/Write), S = 1, DPL = 0, P = 1, L = 0, D = 1, G = 1
    m_entries[2] = 0x00CF92000000FFFFULL;

    // Slots 3-4 (0x18): 64-bit TSS descriptor (initialized to 0, populated via set_tss_descriptor)
    m_entries[3] = 0x0000000000000000ULL;
    m_entries[4] = 0x0000000000000000ULL;

    m_gdtr.limit = static_cast<uint16_t>(sizeof(m_entries) - 1);
    m_gdtr.base = reinterpret_cast<uint64_t>(&m_entries[0]);

    m_initialized = true;
}

void GDTManager::set_tss_descriptor(uint64_t tss_base, uint32_t tss_limit) {
    // 64-bit System Segment (TSS) Descriptor occupies two 8-byte slots:
    // Low 8 bytes:
    //   Limit 15:0  = tss_limit & 0xFFFF
    //   Base 23:0   = tss_base & 0xFFFFFF
    //   Type        = 0x9 (64-bit TSS Available)
    //   S           = 0 (System descriptor)
    //   DPL         = 0 (Ring 0)
    //   P           = 1 (Present)
    //   Limit 19:16 = (tss_limit >> 16) & 0xF
    //   AVL         = 0, L = 0, D/B = 0, G = 0
    //   Base 31:24  = (tss_base >> 24) & 0xFF
    // High 8 bytes:
    //   Base 63:32  = (tss_base >> 32) & 0xFFFFFFFF
    //   Reserved    = 0

    uint64_t limit_low = tss_limit & 0xFFFFULL;
    uint64_t limit_high = (tss_limit >> 16) & 0xFULL;
    uint64_t base_low = tss_base & 0xFFFFFFULL;
    uint64_t base_mid = (tss_base >> 24) & 0xFFULL;
    uint64_t base_high = (tss_base >> 32) & 0xFFFFFFFFULL;

    uint64_t type_attr = 0x89ULL; // P=1, DPL=00, S=0, Type=1001b (64-bit TSS Available)

    m_entries[3] = limit_low |
                   (base_low << 16) |
                   (type_attr << 40) |
                   (limit_high << 48) |
                   (base_mid << 56);

    m_entries[4] = base_high;
}

void GDTManager::load() {
    lgdt(&m_gdtr);
    reload_segments();
}

} // namespace aryntra::arch::x86_64
