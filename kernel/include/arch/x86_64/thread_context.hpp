// Aryntra OS - CPU Thread Context Representation (MS-03.3)
#ifndef ARYNTRA_KERNEL_ARCH_X86_64_THREAD_CONTEXT_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_THREAD_CONTEXT_HPP

#include <stdint.h>
#include <stddef.h>

namespace aryntra::arch::x86_64 {

// Architecture-specific saved CPU register state for thread resumption (160 bytes)
// Distinct from ExceptionFrame: designed for System V AMD64 ABI execution management
struct alignas(16) ThreadContext {
    // Callee-saved general-purpose registers (SysV AMD64 ABI)
    uint64_t r15{0};
    uint64_t r14{0};
    uint64_t r13{0};
    uint64_t r12{0};
    uint64_t rbx{0};
    uint64_t rbp{0};

    // Caller-saved / argument & scratch registers
    uint64_t r11{0};
    uint64_t r10{0};
    uint64_t r9{0};
    uint64_t r8{0};
    uint64_t rax{0};
    uint64_t rcx{0};
    uint64_t rdx{0};
    uint64_t rsi{0};
    uint64_t rdi{0}; // 1st argument in SysV AMD64 ABI

    // Execution control registers
    uint64_t rip{0};
    uint64_t rsp{0};

    // Processor flags and segment selectors
    uint64_t rflags{0x202}; // Bit 9 = IF (Interrupts Enabled), Bit 1 = Reserved (always 1)
    uint16_t cs{0x08};      // GDT KERNEL_CODE_SELECTOR
    uint16_t ss{0x10};      // GDT KERNEL_DATA_SELECTOR
    uint16_t ds{0x10};
    uint16_t es{0x10};
    uint16_t fs{0x10};
    uint16_t gs{0x10};
    uint16_t reserved{0};
};

static_assert(sizeof(ThreadContext) == 160, "ThreadContext must be exactly 160 bytes");
static_assert(alignof(ThreadContext) == 16, "ThreadContext must be 16-byte aligned");
static_assert(offsetof(ThreadContext, r15) == 0, "ThreadContext.r15 offset mismatch");
static_assert(offsetof(ThreadContext, rip) == 120, "ThreadContext.rip offset mismatch");
static_assert(offsetof(ThreadContext, rsp) == 128, "ThreadContext.rsp offset mismatch");
static_assert(offsetof(ThreadContext, rflags) == 136, "ThreadContext.rflags offset mismatch");
static_assert(offsetof(ThreadContext, cs) == 144, "ThreadContext.cs offset mismatch");

} // namespace aryntra::arch::x86_64

#endif // ARYNTRA_KERNEL_ARCH_X86_64_THREAD_CONTEXT_HPP
