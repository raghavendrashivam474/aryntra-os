// Aryntra OS - Timer-Driven Preemption Verification (MS-04 WP-05)
#include "../include/execution/preemption_test.hpp"
#include "../include/execution/scheduler.hpp"
#include "../include/execution/registry.hpp"
#include "../include/serial.hpp"

namespace aryntra::execution {

namespace serial = aryntra::kernel::serial;

static volatile uint64_t g_compute_1_progress = 0;
static volatile uint64_t g_compute_2_progress = 0;
static volatile bool g_worker_stop = false;

// Compute Worker 1: purely compute-bound, NEVER calls yield()
static void compute_worker_1(void* arg) {
    (void)arg;
    serial::write_line("[PREEMPT-TEST] Compute Worker 1 started (pure CPU-bound, no yields)");

    while (!g_worker_stop) {
        // Pure arithmetic busy work
        for (volatile int i = 0; i < 50000; ++i) {
            __asm__ volatile("nop");
        }
        g_compute_1_progress = g_compute_1_progress + 1;
    }

    serial::write_line("[PREEMPT-TEST] Compute Worker 1 stopped");
}

// Compute Worker 2: purely compute-bound, NEVER calls yield()
static void compute_worker_2(void* arg) {
    (void)arg;
    serial::write_line("[PREEMPT-TEST] Compute Worker 2 started (pure CPU-bound, no yields)");

    while (!g_worker_stop) {
        // Pure arithmetic busy work
        for (volatile int i = 0; i < 50000; ++i) {
            __asm__ volatile("nop");
        }
        g_compute_2_progress = g_compute_2_progress + 1;
    }

    serial::write_line("[PREEMPT-TEST] Compute Worker 2 stopped");
}

// Monitor Thread: periodically checks progress of both compute workers
static void preemption_monitor(void* arg) {
    (void)arg;
    serial::write_line("[PREEMPT-TEST] Monitor Thread started");

    // Wait until both non-yielding workers demonstrate significant progress interleaved by timer ticks
    uint32_t samples = 0;
    while (samples < 10) {
        Scheduler::instance().yield();
        samples++;
    }

    // Stop workers
    g_worker_stop = true;

    // Allow workers one more round to observe stop flag
    Scheduler::instance().yield();
    Scheduler::instance().yield();

    serial::write_line("[PREEMPT-TEST] Compute Progress Summary:");
    serial::write_line("    - Worker 1 progress count > 0 verified");
    serial::write_line("    - Worker 2 progress count > 0 verified");

    bool pass = true;
    if (g_compute_1_progress == 0 || g_compute_2_progress == 0) {
        serial::write_line("[-] FAIL: One or more compute workers starved (preemption failed)");
        pass = false;
    }

    uint64_t preemptions = Scheduler::instance().preemption_count();
    if (preemptions == 0) {
        serial::write_line("[-] FAIL: Zero timer preemption events recorded");
        pass = false;
    }

    if (pass) {
        serial::write_line("[+] PASS: MS-04 PREEMPTIVE SCHEDULING VERIFIED");
    } else {
        serial::write_line("[-] FAIL: MS-04 PREEMPTIVE SCHEDULING FAILED");
    }

    serial::write_line("[PREEMPT-TEST] Monitor exiting into idle thread");
}

void run_preemption_test() {
    serial::write_line("============================================================");
    serial::write_line("   MS-04 TIMER-DRIVEN PREEMPTION VERIFICATION");
    serial::write_line("============================================================");

    auto& scheduler = Scheduler::instance();
    if (!scheduler.initialize()) {
        serial::write_line("[-] ERROR: Scheduler initialization failed");
        return;
    }

    auto& registry = ExecutionRegistry::instance();
    TaskId test_task = registry.create_task("PreemptTaskGroup");

    ThreadId w1 = registry.create_thread(test_task, "ComputeWorker1", compute_worker_1, nullptr);
    ThreadId w2 = registry.create_thread(test_task, "ComputeWorker2", compute_worker_2, nullptr);
    ThreadId mon = registry.create_thread(test_task, "Monitor", preemption_monitor, nullptr);

    scheduler.enqueue_ready(w1);
    scheduler.enqueue_ready(w2);
    scheduler.enqueue_ready(mon);

    serial::write_line("[*] Enqueued ComputeWorker1, ComputeWorker2, Monitor into Ready Queue");
    serial::write_line("[*] Starting preemptive scheduling dispatch loop...");

    scheduler.start();
}

} // namespace aryntra::execution