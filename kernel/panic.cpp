// Aryntra OS - Early Kernel Failure & Controlled Halt Implementation (MS-02.1)

#include "include/panic.hpp"
#include "include/serial.hpp"

extern "C" [[noreturn]] void aryntra_arch_halt(void);

namespace aryntra::kernel {

[[noreturn]] void panic(const char* stage, const char* reason) {
    if (serial::is_initialized()) {
        serial::write_line("");
        serial::write_line("[PANIC] Critical early kernel failure detected");
        serial::write_str("[PANIC] Stage: ");
        serial::write_line(stage ? stage : "UNKNOWN");
        serial::write_str("[PANIC] Reason: ");
        serial::write_line(reason ? reason : "Unspecified error");
        serial::write_line("[STATUS] System halted safely (failure state)");
    }
    aryntra_arch_halt();
}

[[noreturn]] void halt_safe() {
    aryntra_arch_halt();
}

} // namespace aryntra::kernel
