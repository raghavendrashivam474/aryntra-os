// Aryntra OS - Task Control Block (TCB) & Lifecycle Interface (MS-03.3)
#ifndef ARYNTRA_KERNEL_EXECUTION_TASK_HPP
#define ARYNTRA_KERNEL_EXECUTION_TASK_HPP

#include <stdint.h>
#include <stddef.h>

namespace aryntra::execution {

using TaskId = uint64_t;
using ThreadId = uint64_t;

constexpr TaskId INVALID_TASK_ID = 0;
constexpr size_t MAX_TASK_NAME_LEN = 16;
constexpr size_t MAX_THREADS_PER_TASK = 8; // Bounded for deterministic early kernel execution

enum class TaskState : uint8_t {
    Created,     // Task descriptor initialized, awaiting child thread or activation
    Active,      // Task actively contains runnable/ready child threads
    Terminating, // Task teardown in progress, terminating child execution entities
    Terminated   // Terminal state, all resources ready for final reclamation
};

const char* task_state_name(TaskState state);

struct TaskControlBlock {
    TaskId      id{INVALID_TASK_ID};
    TaskState   state{TaskState::Created};
    char        name[MAX_TASK_NAME_LEN]{0};

    // Bounded child thread ledger
    ThreadId    threads[MAX_THREADS_PER_TASK]{0};
    size_t      thread_count{0};

    bool is_valid() const {
        return id != INVALID_TASK_ID;
    }

    bool add_thread(ThreadId tid) {
        if (tid == 0 || thread_count >= MAX_THREADS_PER_TASK) {
            return false;
        }
        for (size_t i = 0; i < thread_count; ++i) {
            if (threads[i] == tid) {
                return false; // Reject duplicate thread registration
            }
        }
        threads[thread_count++] = tid;
        return true;
    }

    bool remove_thread(ThreadId tid) {
        for (size_t i = 0; i < thread_count; ++i) {
            if (threads[i] == tid) {
                for (size_t j = i; j < thread_count - 1; ++j) {
                    threads[j] = threads[j + 1];
                }
                threads[--thread_count] = 0;
                return true;
            }
        }
        return false;
    }

    bool contains_thread(ThreadId tid) const {
        for (size_t i = 0; i < thread_count; ++i) {
            if (threads[i] == tid) return true;
        }
        return false;
    }

    void reset() {
        id = INVALID_TASK_ID;
        state = TaskState::Created;
        for (size_t i = 0; i < MAX_TASK_NAME_LEN; ++i) name[i] = 0;
        for (size_t i = 0; i < MAX_THREADS_PER_TASK; ++i) threads[i] = 0;
        thread_count = 0;
    }
};

bool validate_task_transition(TaskState current, TaskState target);

} // namespace aryntra::execution

#endif // ARYNTRA_KERNEL_EXECUTION_TASK_HPP
