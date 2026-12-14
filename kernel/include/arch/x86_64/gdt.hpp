// Aryntra OS - Global Descriptor Table (GDT) Interface (MS-02.4)

#ifndef ARYNTRA_KERNEL_ARCH_X86_64_GDT_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_GDT_HPP

#include <stdint.h>
#include <stddef.h>

namespace aryntra::arch::x86_64 {

// Standard GDT Selector Offsets (TD-01)
constexpr uint16_t KERNEL_CODE_SELECTOR = 0x08; // Slot 1 (DPL=0, Code 64-bit)
constexpr uint16_t KERNEL_DATA_SELECTOR = 0x10; // Slot 2 (DPL=0, Data 64-bit)
constexpr uint16_t TSS_SELECTOR         = 0x18; // Slot 3-4 (DPL=0, TSS 64-bit)

struct [[gnu::packed]] GDTPointer {
    uint16_t limit;
    uint64_t base;
};
static_assert(sizeof(GDTPointer) == 10, "GDTPointer must be exactly 10 bytes");

class GDTManager {
public:
    static GDTManager& instance();

    void initialize();
    void set_tss_descriptor(uint64_t tss_base, uint32_t tss_limit);
    void load();

    bool is_initialized() const { return m_initialized; }

private:
    GDTManager() = default;

    // 5 entries: Null (0), Kernel Code (1), Kernel Data (2), TSS Low (3), TSS High (4)
    static constexpr size_t GDT_ENTRY_COUNT = 5;
    uint64_t m_entries[GDT_ENTRY_COUNT]{0};
    GDTPointer m_gdtr{0, 0};
    bool m_initialized{false};
};

} // namespace aryntra::arch::x86_64

#endif // ARYNTRA_KERNEL_ARCH_X86_64_GDT_HPP
