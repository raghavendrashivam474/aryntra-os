// Aryntra OS - Round-Robin Scheduler Verification (MS-04 WP-03, WP-04, WP-06)
#include "../include/execution/scheduler_test.hpp"
#include "../include/execution/scheduler.hpp"
#include "../include/execution/registry.hpp"
#include "../include/serial.hpp"

namespace aryntra::execution {

namespace serial = aryntra::kernel::serial;

static volatile uint64_t g_task_1_count = 0;
static volatile uint64_t g_task_2_count = 0;
static volatile uint64_t g_task_3_count = 0;
static volatile bool g_test_completed = false;

static void task_thread_1(void* arg) {
    (void)arg;
    serial::write_line("[SCHED-TEST] Task 1 started");
    for (int i = 0; i < 3; ++i) {
        g_task_1_count = g_task_1_count + 1;
        serial::write_line("[SCHED-TEST] Task 1 yielding...");
        Scheduler::instance().yield();
    }
    serial::write_line("[SCHED-TEST] Task 1 completed, exiting");
}

static void task_thread_2(void* arg) {
    (void)arg;
    serial::write_line("[SCHED-TEST] Task 2 started");
    for (int i = 0; i < 3; ++i) {
        g_task_2_count = g_task_2_count + 1;
        serial::write_line("[SCHED-TEST] Task 2 yielding...");
        Scheduler::instance().yield();
    }
    serial::write_line("[SCHED-TEST] Task 2 completed, exiting");
}

static void task_thread_3(void* arg) {
    (void)arg;
    serial::write_line("[SCHED-TEST] Task 3 (Monitor) started");
    
    // Yield while other tasks run and exit
    while (g_task_1_count < 3 || g_task_2_count < 3) {
        g_task_3_count = g_task_3_count + 1;
        Scheduler::instance().yield();
    }

    // Give exiting tasks time to run their exit handlers and enter Terminated state
    for (int i = 0; i < 5; ++i) {
        Scheduler::instance().yield();
    }

    serial::write_line("[SCHED-TEST] Task 3: All worker tasks completed work cycles");

    // Force deferred reclamation cycle on Monitor stack
    Scheduler::instance().process_deferred_reclamation();

    auto& registry = ExecutionRegistry::instance();
    size_t active_threads = registry.active_thread_count();
    
    // Active threads should only be IdleThread + Monitor (2 threads)
    bool reclaim_ok = (active_threads <= 2);
    if (reclaim_ok) {
        serial::write_line("[SCHED-TEST] Deferred stack reclamation verified (active thread count reduced)");
    } else {
        serial::write_line("[-] [SCHED-TEST] ERROR: Terminated thread stacks not reclaimed");
    }

    g_test_completed = true;

    // Verify all requirements
    if (g_task_1_count == 3 && g_task_2_count == 3 && g_test_completed && reclaim_ok) {
        serial::write_line("[+] PASS: MS-04 ROUND-ROBIN SCHEDULER VERIFIED");
    } else {
        serial::write_line("[-] FAIL: MS-04 ROUND-ROBIN SCHEDULER FAILED");
    }

    serial::write_line("[SCHED-TEST] Monitor exiting into idle loop");
}

void run_scheduler_test() {
    serial::write_line("============================================================");
    serial::write_line("   MS-04 ROUND-ROBIN SCHEDULER VERIFICATION");
    serial::write_line("============================================================");

    auto& scheduler = Scheduler::instance();
    if (!scheduler.initialize()) {
        serial::write_line("[-] ERROR: Scheduler initialization failed");
        return;
    }

    auto& registry = ExecutionRegistry::instance();
    TaskId test_task = registry.create_task("SchedTestGroup");

    ThreadId t1 = registry.create_thread(test_task, "Worker1", task_thread_1, nullptr);
    ThreadId t2 = registry.create_thread(test_task, "Worker2", task_thread_2, nullptr);
    ThreadId t3 = registry.create_thread(test_task, "Monitor", task_thread_3, nullptr);

    scheduler.enqueue_ready(t1);
    scheduler.enqueue_ready(t2);
    scheduler.enqueue_ready(t3);

    serial::write_line("[*] Enqueued Worker1, Worker2, Monitor into Ready Queue");
    serial::write_line("[*] Starting scheduler dispatch loop...");

    scheduler.start();
}

} // namespace aryntra::execution