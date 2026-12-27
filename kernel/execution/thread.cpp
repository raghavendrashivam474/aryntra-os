// Aryntra OS - Thread Control Block & Lifecycle State Implementation (MS-03.3 / MS-04)
#include "../include/execution/thread.hpp"
#include "../include/arch/x86_64/context_switch.hpp"
#include "../include/serial.hpp"

namespace aryntra::execution {

const char* thread_state_name(ThreadState state) {
    switch (state) {
        case ThreadState::Created:    return "Created";
        case ThreadState::Ready:      return "Ready";
        case ThreadState::Running:    return "Running";
        case ThreadState::Blocked:    return "Blocked";
        case ThreadState::Terminated: return "Terminated";
        default:                      return "Unknown";
    }
}

bool validate_thread_transition(ThreadState current, ThreadState target) {
    if (current == target) {
        return true; // No-op transition
    }

    switch (current) {
        case ThreadState::Created:
            // Created thread transitions to Ready when prepared, or Terminated on cancellation
            return (target == ThreadState::Ready || target == ThreadState::Terminated);

        case ThreadState::Ready:
            // Ready thread can be scheduled (Running) or cancelled (Terminated)
            return (target == ThreadState::Running || target == ThreadState::Terminated);

        case ThreadState::Running:
            // Running thread can yield (Ready), block on I/O/wait (Blocked), or terminate
            return (target == ThreadState::Ready ||
                    target == ThreadState::Blocked ||
                    target == ThreadState::Terminated);

        case ThreadState::Blocked:
            // Blocked thread unblocks to Ready, or terminates
            return (target == ThreadState::Ready || target == ThreadState::Terminated);

        case ThreadState::Terminated:
            // Terminal state: no resurrection permitted
            return false;

        default:
            return false;
    }
}

void initialize_thread_context(ThreadControlBlock& thread, ThreadEntryPoint entry, void* arg) {
    thread.entry_point = entry;
    thread.argument    = arg;

    auto& ctx = thread.context;
    ctx = arch::x86_64::ThreadContext{};

    // Initial instruction pointer points to entry trampoline
    ctx.rip = reinterpret_cast<uint64_t>(aryntra_thread_entry_trampoline);
    ctx.r12 = reinterpret_cast<uint64_t>(entry);
    ctx.r13 = reinterpret_cast<uint64_t>(arg);
    ctx.rdi = reinterpret_cast<uint64_t>(arg); // 1st argument per System V AMD64 ABI

    // Calculate initial stack pointer at 16-byte aligned offset from top of owned kernel stack
    if (thread.stack.is_valid()) {
        auto top_addr = reinterpret_cast<uintptr_t>(thread.stack.top);
        // Reserve 16 bytes for initial stack frame alignment
        ctx.rsp = static_cast<uint64_t>(top_addr - 16);
    } else {
        ctx.rsp = 0;
    }

    // Standard x86-64 supervisor execution flags and selectors
    ctx.rflags = 0x202; // IF (bit 9) = 1, Reserved (bit 1) = 1
    ctx.cs     = 0x08;  // KERNEL_CODE_SELECTOR
    ctx.ss     = 0x10;  // KERNEL_DATA_SELECTOR
    ctx.ds     = 0x10;
    ctx.es     = 0x10;
    ctx.fs     = 0x10;
    ctx.gs     = 0x10;
}

} // namespace aryntra::execution

