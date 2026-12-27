// Aryntra OS - Single-CPU Round-Robin Scheduler & Lifecycle Manager (MS-04 WP-03, WP-04, WP-05)
#include "../include/execution/scheduler.hpp"
#include "../include/arch/x86_64/context_switch.hpp"
#include "../include/serial.hpp"

namespace aryntra::execution {

namespace serial = aryntra::kernel::serial;

namespace {
// Disables interrupts for a scope and restores the caller's RFLAGS afterwards.
// The saved value lives on the thread's own stack, so it survives a context switch.
struct InterruptGuard {
    uint64_t flags;
    InterruptGuard() { __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory"); }
    ~InterruptGuard() { __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc"); }
    bool were_enabled() const { return (flags & 0x200) != 0; }
};
} // namespace

// Kernel Idle Thread Entry Point (WP-04)
static void kernel_idle_thread_entry(void* arg) {
    (void)arg;
    for (;;) {
        Scheduler::instance().process_deferred_reclamation();
        // Safe low-power idle halt; interrupts re-awaken CPU on timer or I/O tick
        __asm__ volatile("sti; hlt");
    }
}

Scheduler& Scheduler::instance() {
    static Scheduler s_instance;
    return s_instance;
}

void Scheduler::reset() {
    m_current_thread = nullptr;
    m_idle_thread = nullptr;
    m_bootstrap_context.reset();

    for (size_t i = 0; i < MAX_READY_QUEUE_CAPACITY; ++i) {
        m_ready_queue[i] = 0;
    }
    m_ready_head = 0;
    m_ready_tail = 0;
    m_ready_count = 0;

    for (size_t i = 0; i < MAX_DEFERRED_RECLAIM_CAPACITY; ++i) {
        m_deferred_reclaim[i] = 0;
    }
    m_deferred_count = 0;

    m_ticks_in_slice = 0;
    m_context_switches = 0;
    m_preemptions = 0;
    m_initialized = false;
    m_running = false;
}

bool Scheduler::initialize() {
    reset();

    auto& registry = ExecutionRegistry::instance();
    if (!registry.is_initialized()) {
        if (!registry.initialize()) {
            return false;
        }
    }

    // 1. Create dedicated Kernel Task container for system idle thread
    TaskId sys_task_id = registry.create_task("SystemTask");
    if (sys_task_id == INVALID_TASK_ID) {
        return false;
    }

    // 2. Create Kernel Idle Thread (WP-04)
    ThreadId idle_tid = registry.create_thread(sys_task_id, "IdleThread", kernel_idle_thread_entry, nullptr, 16384);
    if (idle_tid == INVALID_THREAD_ID) {
        return false;
    }

    m_idle_thread = registry.get_thread(idle_tid);
    if (!m_idle_thread) {
        return false;
    }

    // Idle thread stays in Created / Ready state until scheduled
    m_idle_thread->state = ThreadState::Ready;

    m_initialized = true;
    return true;
}

bool Scheduler::enqueue_internal(ThreadId id) {
    if (id == INVALID_THREAD_ID || m_ready_count >= MAX_READY_QUEUE_CAPACITY) {
        return false;
    }
    // Check for duplicates
    for (size_t i = 0; i < m_ready_count; ++i) {
        size_t idx = (m_ready_head + i) % MAX_READY_QUEUE_CAPACITY;
        if (m_ready_queue[idx] == id) {
            return false;
        }
    }

    m_ready_queue[m_ready_tail] = id;
    m_ready_tail = (m_ready_tail + 1) % MAX_READY_QUEUE_CAPACITY;
    m_ready_count++;
    return true;
}

ThreadId Scheduler::dequeue_internal() {
    if (m_ready_count == 0) {
        return INVALID_THREAD_ID;
    }
    ThreadId id = m_ready_queue[m_ready_head];
    m_ready_queue[m_ready_head] = 0;
    m_ready_head = (m_ready_head + 1) % MAX_READY_QUEUE_CAPACITY;
    m_ready_count--;
    return id;
}

size_t Scheduler::ready_queue_length() const {
    return m_ready_count;
}

bool Scheduler::enqueue_ready(ThreadId id) {
    InterruptGuard guard;
    if (!m_initialized || id == INVALID_THREAD_ID) return false;
    auto& registry = ExecutionRegistry::instance();
    auto* thread = registry.get_thread(id);
    if (!thread) return false;

    // Do not enqueue idle thread into general ready queue; idle is picked fallback
    if (m_idle_thread && thread->id == m_idle_thread->id) {
        return false;
    }

    if (thread->state != ThreadState::Ready) {
        if (!validate_thread_transition(thread->state, ThreadState::Ready)) {
            return false;
        }
        thread->state = ThreadState::Ready;
    }

    return enqueue_internal(id);
}

void Scheduler::start() {
    InterruptGuard guard;
    if (!m_initialized || m_running) return;
    m_running = true;

    // Select first ready thread or idle thread
    ThreadId next_id = dequeue_internal();
    auto& registry = ExecutionRegistry::instance();

    ThreadControlBlock* next_thread = nullptr;
    if (next_id != INVALID_THREAD_ID) {
        next_thread = registry.get_thread(next_id);
    }
    if (!next_thread) {
        next_thread = m_idle_thread;
    }

    m_current_thread = next_thread;
    m_current_thread->state = ThreadState::Running;
    m_ticks_in_slice = 0;
    m_context_switches++;

    // Initial bootstrap context switch from temporary bootstrap stack
    aryntra_context_switch(nullptr, &m_current_thread->context);
}

void Scheduler::schedule() {
    if (!m_running || !m_initialized) return;

    InterruptGuard guard;
    // Never unmap stacks from interrupt context
    if (guard.were_enabled()) process_deferred_reclamation();

    auto& registry = ExecutionRegistry::instance();
    ThreadId next_id = dequeue_internal();
    ThreadControlBlock* next_thread = nullptr;

    if (next_id != INVALID_THREAD_ID) {
        next_thread = registry.get_thread(next_id);
    }

    // If no threads ready, fall back to idle thread
    if (!next_thread) {
        next_thread = m_idle_thread;
    }

    ThreadControlBlock* prev_thread = m_current_thread;
    if (prev_thread == next_thread) {
        m_ticks_in_slice = 0;
        return; // No switch required
    }

    // Re-queue previous thread if it was still Running (preemption / yield)
    if (prev_thread && prev_thread->state == ThreadState::Running) {
        if (prev_thread != m_idle_thread) {
            prev_thread->state = ThreadState::Ready;
            enqueue_internal(prev_thread->id);
        } else {
            prev_thread->state = ThreadState::Ready;
        }
    }

    m_current_thread = next_thread;
    m_current_thread->state = ThreadState::Running;
    m_ticks_in_slice = 0;
    m_context_switches++;

    if (prev_thread) {
        aryntra_context_switch(&prev_thread->context, &m_current_thread->context);
    } else {
        aryntra_context_switch(nullptr, &m_current_thread->context);
    }
}

void Scheduler::yield() {
    if (!m_running || !m_current_thread) return;
    schedule();
}

void Scheduler::block() {
    InterruptGuard guard;
    if (!m_running || !m_current_thread) return;
    if (m_current_thread == m_idle_thread) return; // Idle thread never blocks

    m_current_thread->state = ThreadState::Blocked;
    schedule();
}

bool Scheduler::unblock(ThreadId id) {
    InterruptGuard guard;
    if (!m_initialized || id == INVALID_THREAD_ID) return false;
    auto& registry = ExecutionRegistry::instance();
    auto* thread = registry.get_thread(id);
    if (!thread || thread->state != ThreadState::Blocked) {
        return false;
    }

    thread->state = ThreadState::Ready;
    return enqueue_internal(id);
}

void Scheduler::terminate_current_thread() {
    InterruptGuard guard;
    if (!m_running || !m_current_thread) return;
    if (m_current_thread == m_idle_thread) return; // Idle thread cannot terminate

    m_current_thread->state = ThreadState::Terminated;

    // Defer stack reclamation to be executed safely on another thread stack
    if (m_deferred_count < MAX_DEFERRED_RECLAIM_CAPACITY) {
        m_deferred_reclaim[m_deferred_count++] = m_current_thread->id;
    }

    schedule();
}

void Scheduler::on_timer_tick() {
    if (!m_running || !m_initialized) return;

    m_ticks_in_slice++;

    // Preemption condition: slice expired and other threads are ready, or idle thread can be preempted
    if (m_ticks_in_slice >= DEFAULT_TIME_SLICE_TICKS || m_current_thread == m_idle_thread) {
        if (m_ready_count > 0) {
            m_preemptions++;
            schedule();
        }
    }
}

void Scheduler::process_deferred_reclamation() {
    InterruptGuard guard;
    if (m_deferred_count == 0) return;

    auto& registry = ExecutionRegistry::instance();
    size_t kept = 0;
    for (size_t i = 0; i < m_deferred_count; ++i) {
        ThreadId tid = m_deferred_reclaim[i];
        if (tid != INVALID_THREAD_ID) {
            // Ensure we never free stack of currently running thread
            if (m_current_thread && m_current_thread->id == tid) {
                m_deferred_reclaim[kept++] = tid; // retry later
                continue;
            }
            registry.destroy_thread(tid);
            m_deferred_reclaim[i] = INVALID_THREAD_ID;
        }
    }
    m_deferred_count = kept;
}

} // namespace aryntra::execution

// Override default exit handler to invoke Scheduler::terminate_current_thread()
extern "C" void aryntra_thread_exit_handler() {
    aryntra::execution::Scheduler::instance().terminate_current_thread();
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}