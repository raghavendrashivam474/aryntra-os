// Aryntra OS - Local APIC Driver Implementation (MS-03.1)
#include "../../../include/arch/x86_64/apic/local_apic.hpp"
#include "../../../include/arch/x86_64/cpu.hpp"
#include "../../../include/serial.hpp"

namespace aryntra::arch::x86_64::apic {

LocalApic& LocalApic::instance() {
    static LocalApic s_instance;
    return s_instance;
}

bool LocalApic::is_supported() {
    uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;
    cpu::cpuid(1, 0, eax, ebx, ecx, edx);
    // EDX bit 9 indicates APIC on-chip
    return (edx & (1U << 9)) != 0;
}

void LocalApic::disable_legacy_pic() {
    // Mask all IRQ lines on both master (0x21) and slave (0xA1) 8259 PICs
    cpu::outb(0x21, 0xFF);
    cpu::io_wait();
    cpu::outb(0xA1, 0xFF);
    cpu::io_wait();
}

uint32_t LocalApic::read_register(uint32_t reg_offset) const {
    if (!m_initialized || m_virt_base == 0) {
        return 0;
    }
    volatile const uint32_t* reg = reinterpret_cast<volatile const uint32_t*>(m_virt_base + reg_offset);
    return *reg;
}

void LocalApic::write_register(uint32_t reg_offset, uint32_t value) {
    if (!m_initialized || m_virt_base == 0) {
        return;
    }
    volatile uint32_t* reg = reinterpret_cast<volatile uint32_t*>(m_virt_base + reg_offset);
    *reg = value;
}

void LocalApic::send_eoi() {
    write_register(LapicRegister::EOI, 0);
}

uint32_t LocalApic::get_id() const {
    return (read_register(LapicRegister::ID) >> 24) & 0xFF;
}

uint32_t LocalApic::get_version() const {
    return read_register(LapicRegister::VERSION) & 0xFF;
}

bool LocalApic::initialize(memory::VirtualMemoryManager& vmm, uint64_t mmio_vaddr) {
    using namespace aryntra::kernel::serial;

    if (!is_supported()) {
        write_line("[APIC] ERROR: CPUID indicates Local APIC is unsupported");
        return false;
    }

    // 1. Discover physical base address from IA32_APIC_BASE MSR (0x1B)
    uint64_t apic_base_msr = cpu::rdmsr(IA32_APIC_BASE_MSR);
    m_phys_base = apic_base_msr & IA32_APIC_BASE_ADDR_MASK;
    if (m_phys_base == 0) {
        m_phys_base = 0xFEE00000ULL; // Standard fallback
    }

    // Ensure Local APIC Global Enable bit (bit 11) is set in MSR
    if (!(apic_base_msr & IA32_APIC_BASE_ENABLE)) {
        apic_base_msr |= IA32_APIC_BASE_ENABLE;
        cpu::wrmsr(IA32_APIC_BASE_MSR, apic_base_msr);
    }

    // 2. Map physical MMIO page to dedicated uncacheable virtual address
    m_virt_base = mmio_vaddr;
    uint64_t existing_phys = 0;
    if (!vmm.translate(m_virt_base, existing_phys)) {
        if (!vmm.map_page(m_virt_base, m_phys_base, memory::PageFlags::WRITABLE | memory::PageFlags::NO_CACHE)) {
            write_line("[APIC] ERROR: Failed to map Local APIC MMIO virtual page");
            return false;
        }
    }

    m_initialized = true;

    // 3. Disable legacy 8259 PIC to prevent interrupt collisions
    disable_legacy_pic();

    // 4. Clear Task Priority Register (TPR) to accept all interrupt priorities
    write_register(LapicRegister::TPR, 0x00);

    // 5. Configure Spurious Interrupt Vector Register (SVR):
    //    Enable APIC software bit (bit 8) | Spurious Vector (0xFF)
    write_register(LapicRegister::SVR, SvrFlags::APIC_SOFTWARE_ENABLE | VectorAllocation::LAPIC_SPURIOUS);

    // 6. Mask all Local Vector Table (LVT) entries initially
    write_register(LapicRegister::LVT_LINT0, LvtFlags::MASKED);
    write_register(LapicRegister::LVT_LINT1, LvtFlags::MASKED);
    write_register(LapicRegister::LVT_THERMAL, LvtFlags::MASKED);
    write_register(LapicRegister::LVT_PERF, LvtFlags::MASKED);
    write_register(LapicRegister::LVT_ERROR, LvtFlags::MASKED);
    write_register(LapicRegister::LVT_TIMER, LvtFlags::MASKED);

    // 7. Clear any pending errors in Error Status Register
    write_register(LapicRegister::ESR, 0);
    write_register(LapicRegister::ESR, 0);

    // 8. Issue initial EOI to clear any lingering in-service interrupts
    send_eoi();

    return true;
}

} // namespace aryntra::arch::x86_64::apic
