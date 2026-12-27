// Aryntra OS - Cooperative Context Switch Verification (MS-04 WP-02)
#include "../include/execution/context_switch_test.hpp"
#include "../include/execution/thread.hpp"
#include "../include/execution/registry.hpp"
#include "../include/arch/x86_64/context_switch.hpp"
#include "../include/serial.hpp"

namespace aryntra::execution {

namespace serial = aryntra::kernel::serial;

static ThreadControlBlock* g_thread_main = nullptr;
static ThreadControlBlock* g_thread_a = nullptr;
static ThreadControlBlock* g_thread_b = nullptr;

static volatile uint64_t g_thread_a_steps = 0;
static volatile uint64_t g_thread_b_steps = 0;
static volatile bool g_thread_a_arg_ok = false;
static volatile bool g_thread_b_arg_ok = false;
static volatile bool g_thread_a_stack_ok = false;
static volatile bool g_thread_b_stack_ok = false;

static void worker_thread_a(void* arg) {
    uint64_t magic_arg = reinterpret_cast<uint64_t>(arg);
    volatile uint64_t local_canary_a = 0xCAFEBABE11223344ULL;

    serial::write_line("[THREAD-A] Worker A reached entry point");
    if (magic_arg == 0xAAAAAAAAAAAAAAAAULL) {
        g_thread_a_arg_ok = true;
    } else {
        serial::write_line("[-] [THREAD-A] ERROR: Argument mismatch");
    }

    // Step 1: Verify stack-local integrity before switch
    if (local_canary_a != 0xCAFEBABE11223344ULL) {
        serial::write_line("[-] [THREAD-A] ERROR: Stack canary corrupted on entry");
    }

    g_thread_a_steps = g_thread_a_steps + 1;
    serial::write_line("[THREAD-A] Step 1 complete. Switching to Worker B...");

    // Cooperative switch: Thread A -> Thread B
    g_thread_a->state = ThreadState::Blocked;
    g_thread_b->state = ThreadState::Running;
    aryntra_context_switch(&g_thread_a->context, &g_thread_b->context);

    serial::write_line("[THREAD-A] Worker A resumed successfully");

    // Step 2: Verify stack-local integrity after returning from switch
    if (local_canary_a != 0xCAFEBABE11223344ULL) {
        serial::write_line("[-] [THREAD-A] ERROR: Stack-local variable corruption detected!");
        g_thread_a_stack_ok = false;
    } else {
        serial::write_line("[THREAD-A] Stack-local variable integrity verified");
        g_thread_a_stack_ok = true;
    }

    g_thread_a_steps = g_thread_a_steps + 1;
    serial::write_line("[THREAD-A] Step 2 complete. Switching to Worker B...");

    // Cooperative switch: Thread A -> Thread B
    g_thread_a->state = ThreadState::Blocked;
    g_thread_b->state = ThreadState::Running;
    aryntra_context_switch(&g_thread_a->context, &g_thread_b->context);

    serial::write_line("[THREAD-A] Worker A final execution step reached");
    g_thread_a_steps = g_thread_a_steps + 1;

    // Return to main kernel thread
    serial::write_line("[THREAD-A] Worker A finished. Returning to Main...");
    g_thread_a->state = ThreadState::Terminated;
    g_thread_main->state = ThreadState::Running;
    aryntra_context_switch(&g_thread_a->context, &g_thread_main->context);
}

static void worker_thread_b(void* arg) {
    uint64_t magic_arg = reinterpret_cast<uint64_t>(arg);
    volatile uint64_t local_canary_b = 0xDEADBEEF55667788ULL;

    serial::write_line("[THREAD-B] Worker B reached entry point");
    if (magic_arg == 0xBBBBBBBBBBBBBBBBULL) {
        g_thread_b_arg_ok = true;
    } else {
        serial::write_line("[-] [THREAD-B] ERROR: Argument mismatch");
    }

    // Step 1: Verify stack-local integrity before switch
    if (local_canary_b != 0xDEADBEEF55667788ULL) {
        serial::write_line("[-] [THREAD-B] ERROR: Stack canary corrupted on entry");
    }

    g_thread_b_steps = g_thread_b_steps + 1;
    serial::write_line("[THREAD-B] Step 1 complete. Switching back to Worker A...");

    // Cooperative switch: Thread B -> Thread A
    g_thread_b->state = ThreadState::Blocked;
    g_thread_a->state = ThreadState::Running;
    aryntra_context_switch(&g_thread_b->context, &g_thread_a->context);

    serial::write_line("[THREAD-B] Worker B resumed successfully");

    // Step 2: Verify stack-local integrity after returning from switch
    if (local_canary_b != 0xDEADBEEF55667788ULL) {
        serial::write_line("[-] [THREAD-B] ERROR: Stack-local variable corruption detected!");
        g_thread_b_stack_ok = false;
    } else {
        serial::write_line("[THREAD-B] Stack-local variable integrity verified");
        g_thread_b_stack_ok = true;
    }

    g_thread_b_steps = g_thread_b_steps + 1;
    serial::write_line("[THREAD-B] Step 2 complete. Switching back to Worker A...");

    // Cooperative switch: Thread B -> Thread A
    g_thread_b->state = ThreadState::Blocked;
    g_thread_a->state = ThreadState::Running;
    aryntra_context_switch(&g_thread_b->context, &g_thread_a->context);
}

void run_context_switch_test() {
    serial::write_line("============================================================");
    serial::write_line("   MS-04 COOPERATIVE CPU CONTEXT SWITCH VERIFICATION");
    serial::write_line("============================================================");

    auto& registry = ExecutionRegistry::instance();

    // Create a task container for testing
    TaskId test_task_id = registry.create_task("cs_test_task");
    if (test_task_id == INVALID_TASK_ID) {
        serial::write_line("[-] ERROR: Failed to create test task container");
        return;
    }

    // Create main thread representation
    ThreadId main_id = registry.create_thread(test_task_id, "MainThread", nullptr, nullptr);
    if (main_id == INVALID_THREAD_ID) {
        serial::write_line("[-] ERROR: Failed to create Main Thread");
        return;
    }
    g_thread_main = registry.get_thread(main_id);
    g_thread_main->state = ThreadState::Running;

    // Create Worker Thread A
    ThreadId th_a_id = registry.create_thread(test_task_id, "WorkerA", worker_thread_a, reinterpret_cast<void*>(0xAAAAAAAAAAAAAAAAULL), 16384);
    if (th_a_id == INVALID_THREAD_ID) {
        serial::write_line("[-] ERROR: Failed to create Worker A");
        return;
    }
    g_thread_a = registry.get_thread(th_a_id);
    g_thread_a->state = ThreadState::Ready;

    // Create Worker Thread B
    ThreadId th_b_id = registry.create_thread(test_task_id, "WorkerB", worker_thread_b, reinterpret_cast<void*>(0xBBBBBBBBBBBBBBBBULL), 16384);
    if (th_b_id == INVALID_THREAD_ID) {
        serial::write_line("[-] ERROR: Failed to create Worker B");
        return;
    }
    g_thread_b = registry.get_thread(th_b_id);
    g_thread_b->state = ThreadState::Ready;

    serial::write_line("[*] Threads created via ExecutionRegistry:");
    serial::write_line("    - Main TCB ID: 1, state: Running");
    serial::write_line("    - Worker A TCB ID: 2, state: Ready");
    serial::write_line("    - Worker B TCB ID: 3, state: Ready");

    serial::write_line("[*] Beginning cooperative context switch sequence: Main -> Worker A...");

    // Initial switch: Main -> Worker A
    g_thread_main->state = ThreadState::Blocked;
    g_thread_a->state = ThreadState::Running;
    aryntra_context_switch(&g_thread_main->context, &g_thread_a->context);

    // Returned to Main Thread
    serial::write_line("[+] Returned to Main Kernel Thread context successfully!");

    // Verification asserts
    bool pass = true;
    if (!g_thread_a_arg_ok || !g_thread_b_arg_ok) {
        serial::write_line("[-] FAIL: Entry argument verification failed");
        pass = false;
    }
    if (!g_thread_a_stack_ok || !g_thread_b_stack_ok) {
        serial::write_line("[-] FAIL: Stack integrity verification failed");
        pass = false;
    }
    if (g_thread_a_steps != 3 || g_thread_b_steps != 2) {
        serial::write_line("[-] FAIL: Step sequence count mismatch");
        pass = false;
    }

    if (pass) {
        serial::write_line("[+] PASS: MS-04 COOPERATIVE CONTEXT SWITCH VERIFIED");
    } else {
        serial::write_line("[-] FAIL: MS-04 COOPERATIVE CONTEXT SWITCH FAILED");
    }
}

} // namespace aryntra::execution