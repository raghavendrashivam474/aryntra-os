// Aryntra OS - Single-CPU Round-Robin Scheduler & Lifecycle Manager (MS-04 WP-03, WP-04, WP-05)
#ifndef ARYNTRA_KERNEL_EXECUTION_SCHEDULER_HPP
#define ARYNTRA_KERNEL_EXECUTION_SCHEDULER_HPP

#include <stdint.h>
#include <stddef.h>
#include "thread.hpp"
#include "registry.hpp"

namespace aryntra::execution {

constexpr size_t MAX_READY_QUEUE_CAPACITY = 64;
constexpr size_t MAX_DEFERRED_RECLAIM_CAPACITY = 64;
constexpr uint32_t DEFAULT_TIME_SLICE_TICKS = 2; // Time slice quantum (ticks)

class Scheduler {
public:
    static Scheduler& instance();

    // Initialize scheduler and create kernel idle thread
    bool initialize();
    bool is_initialized() const { return m_initialized; }
    bool is_running() const { return m_running; }

    // Start scheduling (bootstrap into the first ready thread or idle thread)
    void start();

    // Main scheduling dispatch: select next runnable thread and context switch
    void schedule();

    // Cooperative yield from current running thread
    void yield();

    // Transition current running thread to Blocked and dispatch next
    void block();

    // Unblock a thread by ID, transitioning it to Ready and adding to queue
    bool unblock(ThreadId id);

    // Terminate current thread and defer its stack reclamation
    void terminate_current_thread();

    // Timer tick hook called from LAPIC timer ISR (vector 0x30)
    void on_timer_tick();

    // Enqueue a ready thread
    bool enqueue_ready(ThreadId id);

    // Query active thread pointers
    ThreadControlBlock* current_thread() { return m_current_thread; }
    const ThreadControlBlock* current_thread() const { return m_current_thread; }

    ThreadControlBlock* idle_thread() { return m_idle_thread; }
    const ThreadControlBlock* idle_thread() const { return m_idle_thread; }

    // Reclaim resources of terminated threads (called safely outside their own execution stacks)
    void process_deferred_reclamation();

    // Statistics
    size_t ready_queue_length() const;
    uint64_t context_switch_count() const { return m_context_switches; }
    uint64_t preemption_count() const { return m_preemptions; }

    // Reset scheduler state (for clean test execution)
    void reset();

private:
    Scheduler() = default;

    // Ready queue operations (FIFO ring buffer)
    bool enqueue_internal(ThreadId id);
    ThreadId dequeue_internal();

    ThreadControlBlock* m_current_thread{nullptr};
    ThreadControlBlock* m_idle_thread{nullptr};
    ThreadControlBlock  m_bootstrap_context{}; // Dummy context for initial start()

    // Bounded FIFO Ready Queue
    ThreadId m_ready_queue[MAX_READY_QUEUE_CAPACITY]{0};
    size_t   m_ready_head{0};
    size_t   m_ready_tail{0};
    size_t   m_ready_count{0};

    // Deferred reclamation list (Thread IDs awaiting stack destruction)
    ThreadId m_deferred_reclaim[MAX_DEFERRED_RECLAIM_CAPACITY]{0};
    size_t   m_deferred_count{0};

    uint32_t m_ticks_in_slice{0};
    uint64_t m_context_switches{0};
    uint64_t m_preemptions{0};
    bool     m_initialized{false};
    bool     m_running{false};
};

} // namespace aryntra::execution

#endif // ARYNTRA_KERNEL_EXECUTION_SCHEDULER_HPP