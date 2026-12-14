// Aryntra OS - Exception & Interrupt Subsystem Interface (MS-02.4)

#ifndef ARYNTRA_KERNEL_ARCH_X86_64_INTERRUPTS_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_INTERRUPTS_HPP

#include <stdint.h>
#include "exception_frame.hpp"

namespace aryntra::arch::x86_64 {

// Exception vector definitions
namespace ExceptionVector {
    constexpr uint8_t DIVIDE_ERROR                = 0;
    constexpr uint8_t DEBUG                       = 1;
    constexpr uint8_t NON_MASKABLE_INTERRUPT      = 2;
    constexpr uint8_t BREAKPOINT                  = 3;
    constexpr uint8_t OVERFLOW                    = 4;
    constexpr uint8_t BOUND_RANGE_EXCEEDED        = 5;
    constexpr uint8_t INVALID_OPCODE              = 6;
    constexpr uint8_t DEVICE_NOT_AVAILABLE        = 7;
    constexpr uint8_t DOUBLE_FAULT                = 8;
    constexpr uint8_t COPROCESSOR_SEGMENT_OVERRUN = 9;
    constexpr uint8_t INVALID_TSS                 = 10;
    constexpr uint8_t SEGMENT_NOT_PRESENT         = 11;
    constexpr uint8_t STACK_SEGMENT_FAULT         = 12;
    constexpr uint8_t GENERAL_PROTECTION_FAULT    = 13;
    constexpr uint8_t PAGE_FAULT                  = 14;
    constexpr uint8_t RESERVED_15                 = 15;
    constexpr uint8_t X87_FLOATING_POINT          = 16;
    constexpr uint8_t ALIGNMENT_CHECK             = 17;
    constexpr uint8_t MACHINE_CHECK               = 18;
    constexpr uint8_t SIMD_FLOATING_POINT         = 19;
    constexpr uint8_t VIRTUALIZATION              = 20;
    constexpr uint8_t CONTROL_PROTECTION          = 21;
    constexpr uint8_t HYPERVISOR_INJECTION        = 28;
    constexpr uint8_t VMM_COMMUNICATION           = 29;
    constexpr uint8_t SECURITY                    = 30;
}

// Subsystem initialization: orchestrates GDT, TSS, and IDT in strict dependency order
bool initialize_descriptors();

// Retrieve human-readable name for an architectural exception vector
const char* get_exception_name(uint64_t vector);

} // namespace aryntra::arch::x86_64

// Common C-ABI dispatcher invoked by interrupt_stubs.asm
extern "C" [[noreturn]] void exception_dispatcher(aryntra::arch::x86_64::ExceptionFrame* frame);

#endif // ARYNTRA_KERNEL_ARCH_X86_64_INTERRUPTS_HPP
