// Aryntra OS - Interrupt Descriptor Table (IDT) Interface (MS-02.4)

#ifndef ARYNTRA_KERNEL_ARCH_X86_64_IDT_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_IDT_HPP

#include <stdint.h>
#include <stddef.h>

namespace aryntra::arch::x86_64 {

// Standard 64-bit IDT Gate Descriptor (16 bytes packed)
struct [[gnu::packed]] IDTGate {
    uint16_t offset_low{0};      // Handler target address bits 0..15
    uint16_t selector{0};        // Code segment selector in GDT
    uint8_t  ist{0};             // Bits 0..2 = IST index (0 = legacy RSP0, 1..7 = IST1..IST7)
    uint8_t  type_attributes{0}; // Gate Type (0xE = 64-bit Interrupt), DPL (bits 5-6), Present (bit 7)
    uint16_t offset_middle{0};   // Handler target address bits 16..31
    uint32_t offset_high{0};     // Handler target address bits 32..63
    uint32_t reserved{0};        // Reserved (must be zero)
};
static_assert(sizeof(IDTGate) == 16, "64-bit IDTGate must be exactly 16 bytes");

struct [[gnu::packed]] IDTPointer {
    uint16_t limit;
    uint64_t base;
};
static_assert(sizeof(IDTPointer) == 10, "IDTPointer must be exactly 10 bytes");

// Common gate type attributes
namespace IDTAttributes {
    constexpr uint8_t INTERRUPT_GATE_RING0 = 0x8E; // Present, Ring 0, 64-bit Interrupt Gate
    constexpr uint8_t TRAP_GATE_RING0      = 0x8F; // Present, Ring 0, 64-bit Trap Gate
}

class IDTManager {
public:
    static IDTManager& instance();

    static constexpr size_t IDT_ENTRY_COUNT = 256;

    void initialize();
    void set_gate(uint8_t vector, uint64_t handler_addr, uint8_t ist = 0, uint8_t type_attr = IDTAttributes::INTERRUPT_GATE_RING0);
    void load();

    bool is_initialized() const { return m_initialized; }

private:
    IDTManager() = default;

    IDTGate m_gates[IDT_ENTRY_COUNT]{};
    IDTPointer m_idtr{0, 0};
    bool m_initialized{false};
};

} // namespace aryntra::arch::x86_64

#endif // ARYNTRA_KERNEL_ARCH_X86_64_IDT_HPP
