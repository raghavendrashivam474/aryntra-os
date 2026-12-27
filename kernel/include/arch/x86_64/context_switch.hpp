// Aryntra OS - Architecture Context Switch Primitive (MS-04)
#ifndef ARYNTRA_KERNEL_ARCH_X86_64_CONTEXT_SWITCH_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_CONTEXT_SWITCH_HPP

#include "thread_context.hpp"

extern "C" {
    // Low-level context switch between two ThreadContext structures.
    // If prev is nullptr, only restores next context (bootstrap switch).
    void aryntra_context_switch(aryntra::arch::x86_64::ThreadContext* prev,
                                const aryntra::arch::x86_64::ThreadContext* next);

    // Assembly trampoline for newly created threads
    void aryntra_thread_entry_trampoline();

    // C++ thread exit handler called if thread entry function returns
    void aryntra_thread_exit_handler();
}

#endif // ARYNTRA_KERNEL_ARCH_X86_64_CONTEXT_SWITCH_HPP