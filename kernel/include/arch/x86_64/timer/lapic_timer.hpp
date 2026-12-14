// Aryntra OS - Local APIC Periodic Timer Driver Interface (MS-03.1)
#ifndef ARYNTRA_KERNEL_ARCH_X86_64_LAPIC_TIMER_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_LAPIC_TIMER_HPP

#include <stdint.h>
#include <stddef.h>
#include "../apic/local_apic.hpp"
#include "../interrupts.hpp"

namespace aryntra::arch::x86_64::timer {

// LAPIC Timer Divide Configuration Values (Register 0x3E0)
namespace TimerDivide {
    constexpr uint32_t BY_1   = 0x0B;
    constexpr uint32_t BY_2   = 0x00;
    constexpr uint32_t BY_4   = 0x01;
    constexpr uint32_t BY_8   = 0x02;
    constexpr uint32_t BY_16  = 0x03;
    constexpr uint32_t BY_32  = 0x08;
    constexpr uint32_t BY_64  = 0x09;
    constexpr uint32_t BY_128 = 0x0A;
}

class LapicTimer {
public:
    static LapicTimer& instance();

    // Default initial countdown value for ~100Hz periodic ticks in QEMU
    static constexpr uint32_t DEFAULT_PERIODIC_COUNT = 0x20000;

    // Initialize and start the Local APIC periodic timer on vector 0x30
    bool initialize(apic::LocalApic& lapic,
                    uint8_t vector = apic::VectorAllocation::LAPIC_TIMER,
                    uint32_t initial_count = DEFAULT_PERIODIC_COUNT,
                    uint32_t divide_config = TimerDivide::BY_16);

    // Stop / Mask timer interrupts
    void stop();

    // Query monotonic tick counter
    uint64_t get_ticks() const { return m_ticks; }
    bool is_running() const { return m_running; }

    // Internal ISR callback invoked from IRQ dispatcher
    void handle_tick();

private:
    LapicTimer() = default;

    apic::LocalApic* m_lapic{nullptr};
    uint8_t          m_vector{apic::VectorAllocation::LAPIC_TIMER};
    volatile uint64_t m_ticks{0};
    bool             m_running{false};
};

} // namespace aryntra::arch::x86_64::timer

#endif // ARYNTRA_KERNEL_ARCH_X86_64_LAPIC_TIMER_HPP
