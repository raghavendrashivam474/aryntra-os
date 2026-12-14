// Aryntra OS - CPU Exception Frame Contract (MS-02.4)

#ifndef ARYNTRA_KERNEL_ARCH_X86_64_EXCEPTION_FRAME_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_EXCEPTION_FRAME_HPP

#include <stdint.h>
#include <stddef.h>

namespace aryntra::arch::x86_64 {

// Normalized stack frame received by C++ exception dispatcher (176 bytes)
// Must exactly match the push order in interrupt_stubs.asm
struct [[gnu::packed]] ExceptionFrame {
    // 1. General-purpose registers pushed by isr_common_stub (120 bytes)
    // Pushed in order: RAX..R15, so R15 is at lowest address (TOS)
    uint64_t r15;
    uint64_t r14;
    uint64_t r13;
    uint64_t r12;
    uint64_t r11;
    uint64_t r10;
    uint64_t r9;
    uint64_t r8;
    uint64_t rbp;
    uint64_t rdi;
    uint64_t rsi;
    uint64_t rdx;
    uint64_t rcx;
    uint64_t rbx;
    uint64_t rax;

    // 2. Exception vector and normalized error code (16 bytes)
    uint64_t vector;
    uint64_t error_code;

    // 3. Hardware-pushed exception frame (40 bytes)
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t rsp;
    uint64_t ss;
};

static_assert(sizeof(ExceptionFrame) == 176, "ExceptionFrame must be exactly 176 bytes");
static_assert(offsetof(ExceptionFrame, r15) == 0, "ExceptionFrame.r15 offset mismatch");
static_assert(offsetof(ExceptionFrame, rax) == 112, "ExceptionFrame.rax offset mismatch");
static_assert(offsetof(ExceptionFrame, vector) == 120, "ExceptionFrame.vector offset mismatch");
static_assert(offsetof(ExceptionFrame, error_code) == 128, "ExceptionFrame.error_code offset mismatch");
static_assert(offsetof(ExceptionFrame, rip) == 136, "ExceptionFrame.rip offset mismatch");
static_assert(offsetof(ExceptionFrame, cs) == 144, "ExceptionFrame.cs offset mismatch");
static_assert(offsetof(ExceptionFrame, rflags) == 152, "ExceptionFrame.rflags offset mismatch");
static_assert(offsetof(ExceptionFrame, rsp) == 160, "ExceptionFrame.rsp offset mismatch");
static_assert(offsetof(ExceptionFrame, ss) == 168, "ExceptionFrame.ss offset mismatch");

} // namespace aryntra::arch::x86_64

#endif // ARYNTRA_KERNEL_ARCH_X86_64_EXCEPTION_FRAME_HPP
