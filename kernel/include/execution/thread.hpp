// Aryntra OS - Thread Control Block & Lifecycle Interface (MS-03.3)
#ifndef ARYNTRA_KERNEL_EXECUTION_THREAD_HPP
#define ARYNTRA_KERNEL_EXECUTION_THREAD_HPP

#include <stdint.h>
#include <stddef.h>
#include "task.hpp"
#include "stack.hpp"
#include "../arch/x86_64/thread_context.hpp"

namespace aryntra::execution {

constexpr ThreadId INVALID_THREAD_ID = 0;

enum class ThreadState : uint8_t {
    Created,    // Thread allocated with owned stack, context prepared
    Ready,      // Ready for execution dispatch
    Running,    // Currently executing (simulated / checked in MS-03.3)
    Blocked,    // Waiting on synchronization primitive or resource
    Terminated  // Execution ended, ready for stack release & teardown
};

const char* thread_state_name(ThreadState state);

using ThreadEntryPoint = void (*)(void* arg);

struct ThreadControlBlock {
    ThreadId                    id{INVALID_THREAD_ID};
    TaskId                      task_id{INVALID_TASK_ID};
    ThreadState                 state{ThreadState::Created};
    char                        name[MAX_TASK_NAME_LEN]{0};

    arch::x86_64::ThreadContext context{};
    KernelStack                 stack{};

    ThreadEntryPoint            entry_point{nullptr};
    void*                       argument{nullptr};

    bool is_valid() const {
        return id != INVALID_THREAD_ID && task_id != INVALID_TASK_ID && stack.is_valid();
    }

    void reset() {
        id = INVALID_THREAD_ID;
        task_id = INVALID_TASK_ID;
        state = ThreadState::Created;
        for (size_t i = 0; i < MAX_TASK_NAME_LEN; ++i) name[i] = 0;
        context = arch::x86_64::ThreadContext{};
        stack.reset();
        entry_point = nullptr;
        argument = nullptr;
    }
};

bool validate_thread_transition(ThreadState current, ThreadState target);
void initialize_thread_context(ThreadControlBlock& thread, ThreadEntryPoint entry, void* arg);

} // namespace aryntra::execution

#endif // ARYNTRA_KERNEL_EXECUTION_THREAD_HPP
