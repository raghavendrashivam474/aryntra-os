// Aryntra OS - Execution Registry & Lifecycle Manager Implementation (MS-03.3 / MS-03.4)
#include "../include/execution/registry.hpp"
#include "../include/serial.hpp"
#include "../include/memory/virtual_memory.hpp"
#include "../include/arch/x86_64/context_switch.hpp"

namespace aryntra::execution {

namespace {

void safe_string_copy(char* dest, const char* src, size_t max_len) {
    if (dest == nullptr || max_len == 0) return;
    size_t i = 0;
    if (src != nullptr) {
        while (i < max_len - 1 && src[i] != '\0') {
            dest[i] = src[i];
            i++;
        }
    }
    dest[i] = '\0';
}

} // namespace

ExecutionRegistry& ExecutionRegistry::instance() {
    static ExecutionRegistry s_instance;
    return s_instance;
}

bool ExecutionRegistry::initialize() {
    reset();
    m_initialized = true;
    return true;
}

void ExecutionRegistry::reset() {
    for (size_t i = 0; i < MAX_REGISTRY_THREADS; ++i) {
        if (m_threads[i].id != INVALID_THREAD_ID && m_threads[i].stack.owned) {
            free_kernel_stack(m_threads[i].stack);
        }
        m_threads[i].reset();
    }

    for (size_t i = 0; i < MAX_REGISTRY_TASKS; ++i) {
        m_tasks[i].reset();
    }

    m_next_task_id   = 1;
    m_next_thread_id = 1;
}

TaskId ExecutionRegistry::create_task(const char* name) {
    if (!m_initialized) return INVALID_TASK_ID;

    // Find free task slot
    TaskControlBlock* slot = nullptr;
    for (size_t i = 0; i < MAX_REGISTRY_TASKS; ++i) {
        if (m_tasks[i].id == INVALID_TASK_ID) {
            slot = &m_tasks[i];
            break;
        }
    }

    if (slot == nullptr) {
        return INVALID_TASK_ID; // Registry task capacity reached
    }

    TaskId new_id = m_next_task_id++;
    slot->id = new_id;
    slot->state = TaskState::Created;
    slot->thread_count = 0;
    safe_string_copy(slot->name, name, MAX_TASK_NAME_LEN);

    return new_id;
}

TaskControlBlock* ExecutionRegistry::get_task(TaskId id) {
    if (!m_initialized || id == INVALID_TASK_ID) return nullptr;
    for (size_t i = 0; i < MAX_REGISTRY_TASKS; ++i) {
        if (m_tasks[i].id == id) {
            return &m_tasks[i];
        }
    }
    return nullptr;
}

const TaskControlBlock* ExecutionRegistry::get_task(TaskId id) const {
    if (!m_initialized || id == INVALID_TASK_ID) return nullptr;
    for (size_t i = 0; i < MAX_REGISTRY_TASKS; ++i) {
        if (m_tasks[i].id == id) {
            return &m_tasks[i];
        }
    }
    return nullptr;
}

bool ExecutionRegistry::set_task_state(TaskId id, TaskState new_state) {
    auto* task = get_task(id);
    if (task == nullptr) return false;

    if (!validate_task_transition(task->state, new_state)) {
        return false;
    }

    task->state = new_state;
    return true;
}

bool ExecutionRegistry::destroy_task(TaskId id) {
    auto* task = get_task(id);
    if (task == nullptr) return false;

    // Destroy all remaining child threads owned by this task
    for (size_t i = 0; i < task->thread_count; ++i) {
        ThreadId child_tid = task->threads[i];
        if (child_tid != INVALID_THREAD_ID) {
            auto* child = get_thread(child_tid);
            if (child != nullptr) {
                if (child->stack.owned) {
                    free_kernel_stack(child->stack);
                }
                child->reset();
            }
        }
    }

    task->reset();
    return true;
}

ThreadId ExecutionRegistry::create_thread(TaskId task_id,
                                          const char* name,
                                          ThreadEntryPoint entry,
                                          void* arg,
                                          size_t stack_size) {
    if (!m_initialized) return INVALID_THREAD_ID;

    // 1. Transactional Validation: Parent task must exist
    auto* parent_task = get_task(task_id);
    if (parent_task == nullptr) {
        return INVALID_THREAD_ID;
    }

    // 2. Transactional Validation: Task must have room for another thread
    if (parent_task->thread_count >= MAX_THREADS_PER_TASK) {
        return INVALID_THREAD_ID;
    }

    // 3. Find free thread slot
    ThreadControlBlock* slot = nullptr;
    for (size_t i = 0; i < MAX_REGISTRY_THREADS; ++i) {
        if (m_threads[i].id == INVALID_THREAD_ID) {
            slot = &m_threads[i];
            break;
        }
    }

    if (slot == nullptr) {
        return INVALID_THREAD_ID; // Registry thread capacity reached
    }

    // 4. Allocate dynamic kernel execution stack in dedicated virtual window with guard page
    KernelStack stack;
    if (!allocate_kernel_stack(stack, stack_size)) {
        return INVALID_THREAD_ID; // Stack allocation failed, no resources acquired
    }

    // 5. Transactional Linkage to parent task
    ThreadId new_id = m_next_thread_id++;
    if (!parent_task->add_thread(new_id)) {
        // Rollback: release stack and abort
        free_kernel_stack(stack);
        return INVALID_THREAD_ID;
    }

    // 6. Register thread owner for stack guard triage
    register_stack_thread_owner(stack.slot_index, new_id);

    // 7. Commit descriptor state
    slot->id      = new_id;
    slot->task_id = task_id;
    slot->state   = ThreadState::Created;
    slot->stack   = stack;
    safe_string_copy(slot->name, name, MAX_TASK_NAME_LEN);

    // 8. Initialize CPU execution context
    initialize_thread_context(*slot, entry, arg);

    return new_id;
}

ThreadControlBlock* ExecutionRegistry::get_thread(ThreadId id) {
    if (!m_initialized || id == INVALID_THREAD_ID) return nullptr;
    for (size_t i = 0; i < MAX_REGISTRY_THREADS; ++i) {
        if (m_threads[i].id == id) {
            return &m_threads[i];
        }
    }
    return nullptr;
}

const ThreadControlBlock* ExecutionRegistry::get_thread(ThreadId id) const {
    if (!m_initialized || id == INVALID_THREAD_ID) return nullptr;
    for (size_t i = 0; i < MAX_REGISTRY_THREADS; ++i) {
        if (m_threads[i].id == id) {
            return &m_threads[i];
        }
    }
    return nullptr;
}

bool ExecutionRegistry::set_thread_state(ThreadId id, ThreadState new_state) {
    auto* thread = get_thread(id);
    if (thread == nullptr) return false;

    if (!validate_thread_transition(thread->state, new_state)) {
        return false;
    }

    thread->state = new_state;
    return true;
}

bool ExecutionRegistry::destroy_thread(ThreadId id) {
    auto* thread = get_thread(id);
    if (thread == nullptr) return false;

    // Unlink from parent task
    auto* parent = get_task(thread->task_id);
    if (parent != nullptr) {
        parent->remove_thread(id);
    }

    // Release dynamic kernel execution stack (unmaps virtual pages & returns PMM frames)
    if (thread->stack.owned) {
        free_kernel_stack(thread->stack);
    }

    // Clear descriptor
    thread->reset();
    return true;
}

size_t ExecutionRegistry::active_task_count() const {
    size_t count = 0;
    for (size_t i = 0; i < MAX_REGISTRY_TASKS; ++i) {
        if (m_tasks[i].id != INVALID_TASK_ID) count++;
    }
    return count;
}

size_t ExecutionRegistry::active_thread_count() const {
    size_t count = 0;
    for (size_t i = 0; i < MAX_REGISTRY_THREADS; ++i) {
        if (m_threads[i].id != INVALID_THREAD_ID) count++;
    }
    return count;
}

// Dummy entry point for self-testing
static void test_thread_entry(void* arg) {
    (void)arg;
}

bool ExecutionRegistry::run_self_test() {
    using namespace aryntra::kernel::serial;
    auto& vmm = memory::VirtualMemoryManager::instance();

    write_line("[EXECMGR] Execution management initialization started");

    reset();

    // 1. Task Creation & Lookup Test
    TaskId t1 = create_task("test_task_1");
    if (t1 == INVALID_TASK_ID) return false;
    auto* task1 = get_task(t1);
    if (task1 == nullptr || task1->id != t1 || task1->state != TaskState::Created) return false;
    write_line("[EXECMGR] Task creation verified");

    // 2. Thread Creation & Protected Stack Allocation Test
    ThreadId th1 = create_thread(t1, "test_thread_1", test_thread_entry, reinterpret_cast<void*>(0xCAFE), 16384);
    if (th1 == INVALID_THREAD_ID) return false;
    auto* thread1 = get_thread(th1);
    if (thread1 == nullptr || thread1->id != th1) return false;
    write_line("[EXECMGR] Thread creation with dynamic stack verified");

    // 3. Stack Bounds, Guard Page & 16-Byte Alignment Verification
    if (!thread1->stack.is_valid()) return false;
    if (thread1->stack.guard_page == nullptr) return false;
    if ((reinterpret_cast<uintptr_t>(thread1->stack.top) & 0xF) != 0) return false;
    if (thread1->context.rsp != (reinterpret_cast<uint64_t>(thread1->stack.top) - 16)) return false;
    if (thread1->context.rip != reinterpret_cast<uint64_t>(aryntra_thread_entry_trampoline)) return false;
    if (thread1->context.r12 != reinterpret_cast<uint64_t>(test_thread_entry)) return false;
    if (thread1->entry_point != test_thread_entry) return false;
    if (thread1->context.rdi != 0xCAFE) return false;

    // Verify VMM mapping status: Guard page MUST NOT translate, usable base MUST translate
    uint64_t guard_phys = 0;
    if (vmm.translate(reinterpret_cast<uint64_t>(thread1->stack.guard_page), guard_phys)) {
        return false; // Guard page must be unmapped
    }
    uint64_t usable_phys = 0;
    if (!vmm.translate(reinterpret_cast<uint64_t>(thread1->stack.base), usable_phys)) {
        return false; // Usable stack base must be mapped
    }
    if (usable_phys != thread1->stack.frames[0]) {
        return false; // Virtual translation must match physical ledger
    }

    write_line("[EXECMGR] Stack bounds and 16-byte alignment verified");

    // 4. Thread-to-Task Ownership Validation
    if (thread1->task_id != t1 || !task1->contains_thread(th1)) return false;
    write_line("[EXECMGR] Thread-to-task ownership validated");

    // 5. Valid Lifecycle State Transitions
    if (!set_thread_state(th1, ThreadState::Ready)) return false;
    if (!set_thread_state(th1, ThreadState::Running)) return false;
    if (!set_thread_state(th1, ThreadState::Blocked)) return false;
    if (!set_thread_state(th1, ThreadState::Ready)) return false;
    if (!set_thread_state(th1, ThreadState::Running)) return false;
    if (!set_thread_state(th1, ThreadState::Terminated)) return false;

    if (!set_task_state(t1, TaskState::Active)) return false;
    if (!set_task_state(t1, TaskState::Terminating)) return false;
    if (!set_task_state(t1, TaskState::Terminated)) return false;
    write_line("[EXECMGR] Valid lifecycle state transitions verified");

    // 6. Invalid Lifecycle State Transitions Rejected
    if (set_thread_state(th1, ThreadState::Ready)) return false; // Terminated cannot resurrect
    if (set_task_state(t1, TaskState::Active)) return false;     // Terminated cannot resurrect
    write_line("[EXECMGR] Invalid lifecycle transitions rejected");

    // 7. Cleanup first test objects
    if (!destroy_thread(th1)) return false;
    if (!destroy_task(t1)) return false;
    if (active_task_count() != 0 || active_thread_count() != 0) return false;

    // 8. Transactional Creation Rollback on Failure
    // Attempting to create a thread for non-existent task must fail and acquire no resources
    ThreadId bad_th = create_thread(9999, "bad_thread", test_thread_entry, nullptr, 16384);
    if (bad_th != INVALID_THREAD_ID || active_thread_count() != 0) return false;
    write_line("[EXECMGR] Transactional creation rollback on failure verified");

    // 9. Repeated Create/Destroy Stress Cycle
    for (size_t cycle = 0; cycle < 10; ++cycle) {
        TaskId task = create_task("stress_task");
        if (task == INVALID_TASK_ID) return false;

        ThreadId thread_a = create_thread(task, "stress_th_a", test_thread_entry, nullptr, 8192);
        ThreadId thread_b = create_thread(task, "stress_th_b", test_thread_entry, nullptr, 16384);
        if (thread_a == INVALID_THREAD_ID || thread_b == INVALID_THREAD_ID) return false;

        if (!destroy_thread(thread_a)) return false;
        if (!destroy_thread(thread_b)) return false;
        if (!destroy_task(task)) return false;
    }

    if (active_task_count() != 0 || active_thread_count() != 0) return false;
    write_line("[EXECMGR] Repeated create/destroy cycle stress test passed");

    write_line("[STATUS] Aryntra execution foundation operational");
    return true;
}

} // namespace aryntra::execution
