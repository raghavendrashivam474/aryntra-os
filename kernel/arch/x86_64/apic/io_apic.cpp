// Aryntra OS - I/O APIC Driver Implementation (MS-03.1)
#include "../../../include/arch/x86_64/apic/io_apic.hpp"
#include "../../../include/serial.hpp"

namespace aryntra::arch::x86_64::apic {

IoApic& IoApic::instance() {
    static IoApic s_instance;
    return s_instance;
}

uint32_t IoApic::read_register(uint8_t reg_index) const {
    if (!m_initialized || m_virt_base == 0) {
        return 0;
    }
    volatile uint32_t* reg_sel = reinterpret_cast<volatile uint32_t*>(m_virt_base + IoApicDirectReg::IOREGSEL);
    volatile const uint32_t* reg_win = reinterpret_cast<volatile const uint32_t*>(m_virt_base + IoApicDirectReg::IOWIN);

    *reg_sel = static_cast<uint32_t>(reg_index);
    return *reg_win;
}

void IoApic::write_register(uint8_t reg_index, uint32_t value) {
    if (!m_initialized || m_virt_base == 0) {
        return;
    }
    volatile uint32_t* reg_sel = reinterpret_cast<volatile uint32_t*>(m_virt_base + IoApicDirectReg::IOREGSEL);
    volatile uint32_t* reg_win = reinterpret_cast<volatile uint32_t*>(m_virt_base + IoApicDirectReg::IOWIN);

    *reg_sel = static_cast<uint32_t>(reg_index);
    *reg_win = value;
}

uint64_t IoApic::read_redirection_entry(uint8_t index) const {
    uint8_t reg_low = static_cast<uint8_t>(IoApicIndirectReg::REDTBL + (index * 2));
    uint8_t reg_high = static_cast<uint8_t>(reg_low + 1);

    uint32_t low = read_register(reg_low);
    uint32_t high = read_register(reg_high);

    return (static_cast<uint64_t>(high) << 32) | static_cast<uint64_t>(low);
}

void IoApic::write_redirection_entry(uint8_t index, uint64_t entry) {
    uint8_t reg_low = static_cast<uint8_t>(IoApicIndirectReg::REDTBL + (index * 2));
    uint8_t reg_high = static_cast<uint8_t>(reg_low + 1);

    uint32_t low = static_cast<uint32_t>(entry & 0xFFFFFFFF);
    uint32_t high = static_cast<uint32_t>((entry >> 32) & 0xFFFFFFFF);

    // Write high dword first, then low dword (sets active vector & unmasks atomically)
    write_register(reg_high, high);
    write_register(reg_low, low);
}

uint8_t IoApic::get_id() const {
    return static_cast<uint8_t>((read_register(IoApicIndirectReg::ID) >> 24) & 0x0F);
}

uint8_t IoApic::get_version() const {
    return static_cast<uint8_t>(read_register(IoApicIndirectReg::VERSION) & 0xFF);
}

bool IoApic::initialize(memory::VirtualMemoryManager& vmm, uint64_t phys_base, uint64_t mmio_vaddr) {
    using namespace aryntra::kernel::serial;

    m_phys_base = phys_base;
    m_virt_base = mmio_vaddr;

    // 1. Map physical MMIO page into virtual space with uncacheable attributes
    uint64_t existing_phys = 0;
    if (!vmm.translate(m_virt_base, existing_phys)) {
        if (!vmm.map_page(m_virt_base, m_phys_base, memory::PageFlags::WRITABLE | memory::PageFlags::NO_CACHE)) {
            write_line("[IOAPIC] ERROR: Failed to map I/O APIC MMIO virtual page");
            return false;
        }
    }

    m_initialized = true;

    // 2. Discover max redirection entry count from version register (bits 16..23)
    uint32_t ver_reg = read_register(IoApicIndirectReg::VERSION);
    m_max_redirection_entries = static_cast<uint8_t>(((ver_reg >> 16) & 0xFF) + 1);

    if (m_max_redirection_entries == 0 || m_max_redirection_entries > 64) {
        m_max_redirection_entries = 24; // Fallback to standard 24 entries
    }

    // 3. Defensive initialization: mask all redirection entries initially
    for (uint8_t i = 0; i < m_max_redirection_entries; ++i) {
        uint64_t entry = IoApicRedirectionFlags::MASKED | (VectorAllocation::IRQ_BASE + i);
        write_redirection_entry(i, entry);
    }

    return true;
}

bool IoApic::route_isa_irq(uint8_t irq_pin, uint8_t target_vector, uint8_t dest_lapic_id, bool masked) {
    if (!m_initialized || irq_pin >= m_max_redirection_entries) {
        return false;
    }

    // ISA IRQs: Edge-triggered, Active-High, Fixed Delivery, Physical Destination
    uint32_t low = target_vector |
                   IoApicRedirectionFlags::DELIVERY_FIXED |
                   IoApicRedirectionFlags::DEST_PHYSICAL |
                   IoApicRedirectionFlags::POLARITY_ACTIVE_HIGH |
                   IoApicRedirectionFlags::TRIGGER_EDGE;

    if (masked) {
        low |= IoApicRedirectionFlags::MASKED;
    }

    uint32_t high = static_cast<uint32_t>(dest_lapic_id) << 24;

    uint64_t entry = (static_cast<uint64_t>(high) << 32) | static_cast<uint64_t>(low);
    write_redirection_entry(irq_pin, entry);

    return true;
}

void IoApic::mask_irq(uint8_t irq_pin) {
    if (!m_initialized || irq_pin >= m_max_redirection_entries) {
        return;
    }
    uint64_t entry = read_redirection_entry(irq_pin);
    entry |= IoApicRedirectionFlags::MASKED;
    write_redirection_entry(irq_pin, entry);
}

void IoApic::unmask_irq(uint8_t irq_pin) {
    if (!m_initialized || irq_pin >= m_max_redirection_entries) {
        return;
    }
    uint64_t entry = read_redirection_entry(irq_pin);
    entry &= ~static_cast<uint64_t>(IoApicRedirectionFlags::MASKED);
    write_redirection_entry(irq_pin, entry);
}

} // namespace aryntra::arch::x86_64::apic
