// Aryntra OS - Interrupt Descriptor Table (IDT) Implementation (MS-02.4)

#include "../../include/arch/x86_64/idt.hpp"
#include "../../include/arch/x86_64/gdt.hpp"

namespace aryntra::arch::x86_64 {

namespace {

inline void lidt(const IDTPointer* idtr) {
    asm volatile("lidt (%0)" : : "r"(idtr) : "memory");
}

} // namespace

IDTManager& IDTManager::instance() {
    static IDTManager s_instance;
    return s_instance;
}

void IDTManager::initialize() {
    // Initialize all 256 gates to 0
    for (size_t i = 0; i < IDT_ENTRY_COUNT; ++i) {
        m_gates[i] = IDTGate{};
    }

    m_idtr.limit = static_cast<uint16_t>(sizeof(m_gates) - 1);
    m_idtr.base = reinterpret_cast<uint64_t>(&m_gates[0]);

    m_initialized = true;
}

void IDTManager::set_gate(uint8_t vector, uint64_t handler_addr, uint8_t ist, uint8_t type_attr) {
    auto& gate = m_gates[vector];

    gate.offset_low = static_cast<uint16_t>(handler_addr & 0xFFFF);
    gate.selector = KERNEL_CODE_SELECTOR;
    gate.ist = ist & 0x07; // Bits 0..2
    gate.type_attributes = type_attr;
    gate.offset_middle = static_cast<uint16_t>((handler_addr >> 16) & 0xFFFF);
    gate.offset_high = static_cast<uint32_t>((handler_addr >> 32) & 0xFFFFFFFF);
    gate.reserved = 0;
}

void IDTManager::load() {
    lidt(&m_idtr);
}

} // namespace aryntra::arch::x86_64
