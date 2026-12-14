// Aryntra OS - Local APIC Driver Interface (MS-03.1)
#ifndef ARYNTRA_KERNEL_ARCH_X86_64_LOCAL_APIC_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_LOCAL_APIC_HPP

#include <stdint.h>
#include <stddef.h>
#include "apic_registers.hpp"
#include "../../../memory/virtual_memory.hpp"

namespace aryntra::arch::x86_64::apic {

class LocalApic {
public:
    static LocalApic& instance();

    // Check CPUID for on-chip Local APIC availability
    static bool is_supported();

    // Initialize Local APIC: map MMIO, enable in MSR & SVR, mask legacy PIC
    bool initialize(memory::VirtualMemoryManager& vmm, uint64_t mmio_vaddr = LAPIC_DEFAULT_VADDR);

    // Send End-of-Interrupt (EOI)
    void send_eoi();

    // Read and Write 32-bit aligned MMIO registers
    uint32_t read_register(uint32_t reg_offset) const;
    void write_register(uint32_t reg_offset, uint32_t value);

    // Getters
    uint32_t get_id() const;
    uint32_t get_version() const;
    uint64_t get_physical_base() const { return m_phys_base; }
    uint64_t get_virtual_base() const { return m_virt_base; }
    bool is_initialized() const { return m_initialized; }

    // Mask the legacy 8259 Master & Slave PIC to prevent conflicting IRQs
    static void disable_legacy_pic();

private:
    LocalApic() = default;

    uint64_t m_phys_base{0};
    uint64_t m_virt_base{0};
    bool m_initialized{false};
};

} // namespace aryntra::arch::x86_64::apic

#endif // ARYNTRA_KERNEL_ARCH_X86_64_LOCAL_APIC_HPP
