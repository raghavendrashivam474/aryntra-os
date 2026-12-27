**Subject: MS-04 — Preemptive CPU Scheduling & Context Switching — Implementation Report**

---

**Executive Summary**

Milestone MS-04 has been completed on branch `feature/ms-04-preemptive-scheduling`, branched from baseline `v-M-03.4` (commit `c741c2e3be29ce4eb9c033de330aa25510c3bd69`). All seven acceptance criteria have been implemented, verified against automated QEMU test harnesses, and documented. The working tree is ready for final review and merge. No intermediate commits were made during development; all changes are staged in the working tree as per milestone discipline.

---

**1. Scope and Deliverables**

| Deliverable | Status | Verification |
|---|---|---|
| Context-switch primitive (`aryntra_context_switch`) | ✅ Complete | `context-switch-verify` |
| First-time thread entry trampoline | ✅ Complete | `context-switch-verify`, `scheduler-verify` |
| Single-CPU round-robin scheduler (`Scheduler`) | ✅ Complete | `scheduler-verify` |
| Thread lifecycle state machine (`Created → Ready → Running ↔ Blocked → Terminated`) | ✅ Complete | `scheduler-verify` |
| Kernel idle thread (`hlt` low-power loop) | ✅ Complete | `scheduler-verify`, `preemption-verify` |
| Timer-driven preemption (LAPIC vector `0x30`) | ✅ Complete | `preemption-verify` |
| Deferred stack reclamation (no active-stack free) | ✅ Complete | `scheduler-verify` |
| Full regression across BIOS/UEFI/exception/stack-guard/cooperative/preemptive | ✅ Complete | All 7 suites pass |

---

**2. What Was Implemented**

**2.1 Context Switch Primitive (WP-02)**

The lowest-level component is a NASM assembly routine at `kernel/arch/x86_64/context_switch.asm`. It exports two symbols:

- `aryntra_context_switch(ThreadContext* prev, const ThreadContext* next)` — saves callee-saved registers (`rbx`, `rbp`, `r12`–`r15`) to the outgoing context, stores the return RIP as the resume address, records the post-`ret` RSP, swaps to the incoming stack, restores callee-saved registers and `rdi`/`rsi` (for argument forwarding), then `ret` into the incoming RIP. If `prev` is null, it bootstraps directly into `next` without saving.

- `aryntra_thread_entry_trampoline` — first-time thread entry point. It executes `sti`, moves the thread argument from `r13` into `rdi`, calls the entry function in `r12`, and if the entry function returns, calls `aryntra_thread_exit_handler`.

The C++ side in `kernel/execution/thread.cpp` sets up each new thread's `ThreadContext` with `rip = trampoline`, `r12 = entry`, `r13 = arg`, `rsp = stack_top - 16` (16-byte aligned), and `rflags = 0x202` (IF=1).

**2.2 Round-Robin Scheduler (WP-03)**

`kernel/execution/scheduler.cpp` implements a single-CPU round-robin scheduler as a singleton. Key properties:

- Uses the existing `ExecutionRegistry` TCB instances — no duplicate registries, no secondary ID spaces.
- Bounded FIFO ready queue (64 entries, no heap allocation).
- Lifecycle transitions enforced via `validate_thread_transition()` from MS-03.3.
- `schedule()` selects the next thread from the queue, or falls back to the idle thread if the queue is empty.
- All queue-mutating operations (`schedule`, `enqueue_ready`, `block`, `unblock`, `terminate_current_thread`) are guarded by an RAII `InterruptGuard` that saves and restores `RFLAGS` on the thread's own stack, preventing timer ISR re-entrancy mid-queue-operation.

**2.3 Kernel Idle Thread (WP-04)**

A dedicated idle thread (`kernel_idle_thread_entry`) is created under a system task during `Scheduler::initialize()`. It runs `sti; hlt` in a loop. Critically, it also calls `process_deferred_reclamation()` on each wakeup, providing a safe execution context for stack teardown that is never the stack being torn down.

**2.4 Deferred Stack Reclamation (WP-04)**

When a thread terminates (via `terminate_current_thread()` or the exit trampoline), its stack is not immediately unmapped. Instead, its ID is pushed into a deferred reclaim list. `process_deferred_reclamation()` — called from `schedule()` (when not in ISR context) and from the idle thread — iterates the list and calls `ExecutionRegistry::destroy_thread()` for each entry that is not the currently running thread. If an entry cannot be reclaimed (it is the current thread), it is compacted back into the list for a future cycle rather than silently discarded.

**2.5 Timer-Driven Preemption (WP-05)**

The LAPIC timer ISR (`irq_dispatcher` in `kernel/arch/x86_64/interrupts.cpp`) was extended to call `Scheduler::on_timer_tick()` after EOI, but only when the interrupt vector is `0x30` (the LAPIC timer vector). `on_timer_tick()` increments a per-thread tick counter; when the counter reaches `DEFAULT_TIME_SLICE_TICKS` (2 ticks), and the ready queue is non-empty, it triggers `schedule()`, causing a preemption. The idle thread is also preemptible, ensuring it never starves runnable threads.

---

**3. Problems Encountered and Mitigations**

| ID | Problem | Root Cause | Mitigation |
|---|---|---|---|
| DEF-01 | PowerShell here-strings injecting null bytes (`0x00`) into generated files | Backticks (`` `0 ``, `` `r ``) are expanded inside `@" ... "@` in Windows PowerShell | Standardized all file-generation scripts on single-quoted here-strings (`@' ... '@`) and format operators |
| DEF-02 | `build.py --clean` rejected | `--clean` is not a recognized flag; valid target is `--target clean` | Used `--target clean` consistently |
| DEF-03 | `Tee-Object -Encoding utf8` failed on PowerShell 5.1 | `Tee-Object` lacks `-Encoding` in PS 5.1 | Captured output in memory and wrote with `[System.IO.File]::WriteAllText` |
| DEF-04 | `SyntaxError` in `build.py` | `elif` block had 8 leading spaces instead of 4 | Targeted line-by-line replacement |
| DEF-05 | `use of undeclared identifier 'serial'` in test files | Missing namespace qualification (`aryntra::kernel::serial`) | Added `namespace serial = aryntra::kernel::serial;` alias |
| DEF-06 | C++20 deprecation warnings on `volatile uint64_t` increments | `var++` on volatile types is deprecated in C++20 | Changed to `var = var + 1` |
| DEF-07 | Test harness called non-existent `allocate_thread()` on `ExecutionRegistry` | Assumed direct allocation API; actual API is `create_thread(task_id, ...)` | Rewrote test to use transactional `create_task` → `create_thread` |
| DEF-08 | `EXECMGR_TEST` panic after introducing trampoline | Legacy self-test asserted `ctx.rip == test_thread_entry`, but MS-04 sets `ctx.rip = trampoline` and `r12 = entry` | Updated `registry.cpp` self-test to assert `rip == trampoline`, `r12 == entry`, `entry_point == entry` |
| DEF-09 | `ld.lld: duplicate symbol aryntra_thread_exit_handler` | Defined in both `thread.cpp` and `scheduler.cpp` | Removed from `thread.cpp`; kept single definition in `scheduler.cpp` calling `terminate_current_thread()` |
| DEF-10 | `build.py` rejected `--target context-switch-verify` | Target not in argparse `choices` array | Added to `choices` |
| DEF-11 | `no member named 'Scheduler'` in `interrupts.cpp` | Include-path replacement script used `../../../include/...` instead of `../../include/...` | Fixed to exact relative depth |
| DEF-12 | Interrupt re-entrancy during queue manipulation | `schedule()`, `enqueue_ready()`, etc. ran with interrupts enabled; timer ISR could fire mid-operation | Implemented RAII `InterruptGuard` (pushfq/popfq) saving `RFLAGS` on the thread's own stack |
| DEF-13 | Memory unmapping from ISR context | `process_deferred_reclamation()` was called unconditionally from `schedule()`, including when `schedule()` was invoked from the timer ISR | Guarded with `if (guard.were_enabled())`; idle thread also periodically processes reclaim list |
| DEF-14 | Skipped reclaim entries were silently discarded (stack leak) | If `process_deferred_reclamation()` encountered the current thread, it reset the count to 0 without preserving the skipped entry | Implemented array compaction (`kept` counter) retaining unreclaimed entries for the next cycle |

---

**4. Verification Results**

All seven automated test suites executed headlessly in QEMU with serial log capture:

```
boot-verify           PASS (14 boot markers confirmed)
uefi-verify           PASS (OVMF + Limine, paging valid)
exception-verify      PASS (CR2, vector 14, register dump, halt)
stack-guard-verify    PASS (slot 0, thread owner 0, guard confirmed)
context-switch-verify PASS (callee-saved integrity, stack canaries preserved)
scheduler-verify      PASS (round-robin yield, deferred reclaim verified, active count reduced)
preemption-verify     PASS (non-yielding workers interleaved by timer, zero starvation)
```

---

**5. Repository State**

All changes are in the working tree on `feature/ms-04-preemptive-scheduling`, uncommitted as per milestone discipline. The following files were added or modified:

**New files:**
```
kernel/include/arch/x86_64/context_switch.hpp
kernel/arch/x86_64/context_switch.asm
kernel/include/execution/scheduler.hpp
kernel/execution/scheduler.cpp
kernel/include/execution/scheduler_test.hpp
kernel/execution/scheduler_test.cpp
kernel/include/execution/preemption_test.hpp
kernel/execution/preemption_test.cpp
kernel/include/execution/context_switch_test.hpp
kernel/execution/context_switch_test.cpp
docs/sprints/MS04/investigation_report.md
docs/sprints/MS04/design_proposal.md
docs/sprints/MS04/checkpoint_summary.md
docs/sprints/MS04/verification_summary.md
docs/sprints/MS04/Defect_register.md
docs/sprints/MS04/RLA_ledger.md
```

**Modified files:**
```
kernel/execution/thread.cpp        (trampoline-based context init)
kernel/execution/registry.cpp      (self-test updated for trampoline)
kernel/arch/x86_64/interrupts.cpp  (timer preemption hook)
kernel/main.cpp                    (test hooks for all MS-04 suites)
tools/build.py                     (new targets + compilation rules)
```

---

**6. Sign-Off**

MS-04 is complete. All acceptance criteria are implemented and verified. The codebase is stable across BIOS and UEFI boot paths, all prior milestone regressions (exception handling, stack guard, memory management) continue to pass, and the new preemptive scheduler is operational with validated lifecycle transitions, deferred stack reclamation, and timer-driven preemption.

Ready for review and merge.