// Aryntra OS - Advanced Programmable Interrupt Controller (APIC) Register Definitions (MS-03.1)
#ifndef ARYNTRA_KERNEL_ARCH_X86_64_APIC_REGISTERS_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_APIC_REGISTERS_HPP

#include <stdint.h>

namespace aryntra::arch::x86_64::apic {

// MSR Definitions
constexpr uint32_t IA32_APIC_BASE_MSR        = 0x01B;
constexpr uint64_t IA32_APIC_BASE_ENABLE     = 1ULL << 11;
constexpr uint64_t IA32_APIC_BASE_BSP        = 1ULL << 8;
constexpr uint64_t IA32_APIC_BASE_ADDR_MASK  = 0x000FFFFFFFFF000ULL;

// Default Dedicated MMIO Virtual Addresses (ADR-0003)
constexpr uint64_t LAPIC_DEFAULT_VADDR       = 0xFFFFFF7000000000ULL;
constexpr uint64_t IOAPIC_DEFAULT_VADDR      = 0xFFFFFF7000001000ULL;

// Local APIC Register Offsets (32-bit aligned MMIO)
namespace LapicRegister {
    constexpr uint32_t ID                    = 0x020;
    constexpr uint32_t VERSION               = 0x030;
    constexpr uint32_t TPR                   = 0x080; // Task Priority Register
    constexpr uint32_t APR                   = 0x090; // Arbitration Priority Register
    constexpr uint32_t PPR                   = 0x0A0; // Processor Priority Register
    constexpr uint32_t EOI                   = 0x0B0; // End of Interrupt Register
    constexpr uint32_t RRD                   = 0x0C0; // Remote Read Register
    constexpr uint32_t LDR                   = 0x0D0; // Logical Destination Register
    constexpr uint32_t DFR                   = 0x0E0; // Destination Format Register
    constexpr uint32_t SVR                   = 0x0F0; // Spurious Interrupt Vector Register
    constexpr uint32_t ISR_BASE              = 0x100; // In-Service Registers (0x100..0x170)
    constexpr uint32_t TMR_BASE              = 0x180; // Trigger Mode Registers (0x180..0x1F0)
    constexpr uint32_t IRR_BASE              = 0x200; // Interrupt Request Registers (0x200..0x270)
    constexpr uint32_t ESR                   = 0x280; // Error Status Register
    constexpr uint32_t ICR_LOW               = 0x300; // Interrupt Command Register 0-31
    constexpr uint32_t ICR_HIGH              = 0x310; // Interrupt Command Register 32-63
    constexpr uint32_t LVT_TIMER             = 0x320; // LVT Timer Register
    constexpr uint32_t LVT_THERMAL           = 0x330; // LVT Thermal Sensor Register
    constexpr uint32_t LVT_PERF              = 0x340; // LVT Performance Monitor Register
    constexpr uint32_t LVT_LINT0             = 0x350; // LVT LINT0 Register
    constexpr uint32_t LVT_LINT1             = 0x360; // LVT LINT1 Register
    constexpr uint32_t LVT_ERROR             = 0x370; // LVT Error Register
    constexpr uint32_t TIMER_INIT_COUNT      = 0x380; // Initial Count Register (Timer)
    constexpr uint32_t TIMER_CURRENT_COUNT   = 0x390; // Current Count Register (Timer)
    constexpr uint32_t TIMER_DIVIDE_CONFIG   = 0x3E0; // Divide Configuration Register (Timer)
}

// Spurious Vector Register (SVR) Bits
namespace SvrFlags {
    constexpr uint32_t APIC_SOFTWARE_ENABLE  = 1U << 8;
    constexpr uint32_t SPURIOUS_VECTOR_MASK  = 0x0FF;
}

// Local Vector Table (LVT) Flags
namespace LvtFlags {
    constexpr uint32_t MASKED                = 1U << 16;
    constexpr uint32_t TIMER_PERIODIC        = 1U << 17;
    constexpr uint32_t TIMER_ONE_SHOT        = 0U << 17;
    constexpr uint32_t TIMER_TSC_DEADLINE    = 2U << 17;
}

// Standard Allocated Vectors (ADR-0003)
namespace VectorAllocation {
    constexpr uint8_t IRQ_BASE               = 0x20; // Vectors 0x20..0x2F (32..47)
    constexpr uint8_t LAPIC_TIMER            = 0x30; // Vector 0x30 (48)
    constexpr uint8_t LAPIC_SPURIOUS         = 0xFF; // Vector 0xFF (255)
}

} // namespace aryntra::arch::x86_64::apic

#endif // ARYNTRA_KERNEL_ARCH_X86_64_APIC_REGISTERS_HPP
