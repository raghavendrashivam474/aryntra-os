// Aryntra OS - Execution Registry & Lifecycle Manager (MS-03.3)
#ifndef ARYNTRA_KERNEL_EXECUTION_REGISTRY_HPP
#define ARYNTRA_KERNEL_EXECUTION_REGISTRY_HPP

#include <stdint.h>
#include <stddef.h>
#include "task.hpp"
#include "thread.hpp"
#include "stack.hpp"

namespace aryntra::execution {

constexpr size_t MAX_REGISTRY_TASKS   = 32;
constexpr size_t MAX_REGISTRY_THREADS = 64;

class ExecutionRegistry {
public:
    static ExecutionRegistry& instance();

    bool initialize();
    bool is_initialized() const { return m_initialized; }

    // --- Task Lifecycle Management ---
    TaskId create_task(const char* name);
    TaskControlBlock* get_task(TaskId id);
    const TaskControlBlock* get_task(TaskId id) const;
    bool set_task_state(TaskId id, TaskState new_state);
    bool destroy_task(TaskId id);

    // --- Thread Lifecycle Management (Transactional) ---
    ThreadId create_thread(TaskId task_id,
                          const char* name,
                          ThreadEntryPoint entry,
                          void* arg,
                          size_t stack_size = DEFAULT_KERNEL_STACK_SIZE);
    ThreadControlBlock* get_thread(ThreadId id);
    const ThreadControlBlock* get_thread(ThreadId id) const;
    bool set_thread_state(ThreadId id, ThreadState new_state);
    bool destroy_thread(ThreadId id);

    // --- Subsystem Statistics & Inspection ---
    size_t active_task_count() const;
    size_t active_thread_count() const;
    void reset();

    // --- Subsystem Self-Test Suite ---
    bool run_self_test();

private:
    ExecutionRegistry() = default;

    TaskControlBlock   m_tasks[MAX_REGISTRY_TASKS]{};
    ThreadControlBlock m_threads[MAX_REGISTRY_THREADS]{};

    TaskId   m_next_task_id{1};
    ThreadId m_next_thread_id{1};

    bool     m_initialized{false};
};

} // namespace aryntra::execution

#endif // ARYNTRA_KERNEL_EXECUTION_REGISTRY_HPP
