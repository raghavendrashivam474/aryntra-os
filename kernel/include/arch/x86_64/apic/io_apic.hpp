// Aryntra OS - I/O APIC Driver Interface (MS-03.1)
#ifndef ARYNTRA_KERNEL_ARCH_X86_64_IO_APIC_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_IO_APIC_HPP

#include <stdint.h>
#include <stddef.h>
#include "apic_registers.hpp"
#include "../../../memory/virtual_memory.hpp"

namespace aryntra::arch::x86_64::apic {

// I/O APIC Direct MMIO Register Offsets
namespace IoApicDirectReg {
    constexpr uint32_t IOREGSEL = 0x00; // I/O Register Select Register
    constexpr uint32_t IOWIN    = 0x10; // I/O Window Register
}

// I/O APIC Indirect Register Indexes
namespace IoApicIndirectReg {
    constexpr uint8_t ID       = 0x00; // I/O APIC ID
    constexpr uint8_t VERSION  = 0x01; // I/O APIC Version and Max Redirection Entries
    constexpr uint8_t ARB      = 0x02; // I/O APIC Arbitration ID
    constexpr uint8_t REDTBL   = 0x10; // Redirection Table Base (Entries 0..23, 2 regs per entry)
}

// I/O APIC Redirection Table Bitmask Flags
namespace IoApicRedirectionFlags {
    constexpr uint32_t DELIVERY_FIXED        = 0x000;
    constexpr uint32_t DELIVERY_LOWEST_PRIO  = 0x100;
    constexpr uint32_t DEST_PHYSICAL         = 0x000;
    constexpr uint32_t DEST_LOGICAL          = 0x800;
    constexpr uint32_t POLARITY_ACTIVE_HIGH  = 0x0000;
    constexpr uint32_t POLARITY_ACTIVE_LOW   = 0x2000;
    constexpr uint32_t TRIGGER_EDGE          = 0x0000;
    constexpr uint32_t TRIGGER_LEVEL         = 0x8000;
    constexpr uint32_t MASKED                = 0x10000;
}

class IoApic {
public:
    static IoApic& instance();

    // Standard default physical base for primary I/O APIC on PC/QEMU platforms
    static constexpr uint64_t DEFAULT_PHYS_BASE = 0xFEC00000ULL;

    // Initialize I/O APIC: map MMIO, inspect capabilities, and mask all lines
    bool initialize(memory::VirtualMemoryManager& vmm,
                    uint64_t phys_base = DEFAULT_PHYS_BASE,
                    uint64_t mmio_vaddr = IOAPIC_DEFAULT_VADDR);

    // Read and Write indirect 32-bit registers via IOREGSEL / IOWIN
    uint32_t read_register(uint8_t reg_index) const;
    void write_register(uint8_t reg_index, uint32_t value);

    // Redirection Table Entry manipulation
    uint64_t read_redirection_entry(uint8_t index) const;
    void write_redirection_entry(uint8_t index, uint64_t entry);

    // Configure and route an ISA IRQ pin to a specific interrupt vector and destination LAPIC
    bool route_isa_irq(uint8_t irq_pin, uint8_t target_vector, uint8_t dest_lapic_id, bool masked = false);

    // Mask / Unmask individual pins
    void mask_irq(uint8_t irq_pin);
    void unmask_irq(uint8_t irq_pin);

    // Getters
    uint8_t get_id() const;
    uint8_t get_version() const;
    uint8_t get_max_redirection_entries() const { return m_max_redirection_entries; }
    uint64_t get_physical_base() const { return m_phys_base; }
    uint64_t get_virtual_base() const { return m_virt_base; }
    bool is_initialized() const { return m_initialized; }

private:
    IoApic() = default;

    uint64_t m_phys_base{0};
    uint64_t m_virt_base{0};
    uint8_t  m_max_redirection_entries{0};
    bool     m_initialized{false};
};

} // namespace aryntra::arch::x86_64::apic

#endif // ARYNTRA_KERNEL_ARCH_X86_64_IO_APIC_HPP
