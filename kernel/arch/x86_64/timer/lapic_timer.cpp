// Aryntra OS - Local APIC Periodic Timer Driver Implementation (MS-03.1)
#include "../../../include/arch/x86_64/timer/lapic_timer.hpp"
#include "../../../include/serial.hpp"

namespace aryntra::arch::x86_64::timer {

namespace {
// C-style bounce function for IRQ registration
void lapic_timer_isr_bounce(const ExceptionFrame*) {
    LapicTimer::instance().handle_tick();
}
} // namespace

LapicTimer& LapicTimer::instance() {
    static LapicTimer s_instance;
    return s_instance;
}

void LapicTimer::handle_tick() {
    // Lightweight non-blocking tick increment; no serial I/O in ISR
    m_ticks++;
}

bool LapicTimer::initialize(apic::LocalApic& lapic, uint8_t vector, uint32_t initial_count, uint32_t divide_config) {
    if (!lapic.is_initialized()) {
        return false;
    }

    m_lapic = &lapic;
    m_vector = vector;
    m_ticks = 0;

    // 1. Register IRQ callback handler in the interrupt dispatcher
    if (!register_irq_handler(m_vector, lapic_timer_isr_bounce)) {
        return false;
    }

    // 2. Configure Timer Divide Configuration Register (0x3E0)
    m_lapic->write_register(apic::LapicRegister::TIMER_DIVIDE_CONFIG, divide_config);

    // 3. Configure LVT Timer Register (0x320): Periodic Mode | Vector
    uint32_t lvt_val = apic::LvtFlags::TIMER_PERIODIC | m_vector;
    m_lapic->write_register(apic::LapicRegister::LVT_TIMER, lvt_val);

    // 4. Set Initial Count Register (0x380) to arm and start the periodic timer
    m_lapic->write_register(apic::LapicRegister::TIMER_INIT_COUNT, initial_count);

    m_running = true;
    return true;
}

void LapicTimer::stop() {
    if (m_lapic != nullptr && m_lapic->is_initialized()) {
        // Mask LVT timer entry and clear initial count
        m_lapic->write_register(apic::LapicRegister::LVT_TIMER, apic::LvtFlags::MASKED);
        m_lapic->write_register(apic::LapicRegister::TIMER_INIT_COUNT, 0);
    }
    m_running = false;
}

} // namespace aryntra::arch::x86_64::timer
