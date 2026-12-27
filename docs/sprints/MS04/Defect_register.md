# MS-04 Defect Register & Resolution Ledger

## Overview
This document records every anomaly, defect, compiler diagnostic, and runtime failure encountered during the implementation of MS-04 (Preemptive CPU Scheduling & Context Switching), along with the root cause, immediate remediation, and prevention verification.

---

## Defect Summary Table

| Defect ID | Category | Subsystem / File | Symptom / Error | Root Cause | Status |
| :--- | :--- | :--- | :--- | :--- | :---: |
| **DEF-01** | Tooling / Shell | PowerShell Scripts | Text truncation, missing variables, null byte (`0x00`) injection | Double-quoted here-strings (`@" ... "@`) interpolated backticks and special chars | **RESOLVED** |
| **DEF-02** | Tooling / CLI | `tools/build.py` | `build.py: error: unrecognized arguments: --clean` | Subsystem flag mismatch (`--target clean` vs `--clean`) | **RESOLVED** |
| **DEF-03** | Tooling / Shell | PowerShell 5.1 CLI | `Tee-Object : A parameter cannot be found that matches parameter name 'Encoding'` | PowerShell 5.1 `Tee-Object` lacks `-Encoding` flag | **RESOLVED** |
| **DEF-04** | Compilation / Grammar | `tools/build.py` | `SyntaxError: unindent does not match any outer indentation level` | Mismatched leading indentation (8 spaces instead of 4) at line 1092 | **RESOLVED** |
| **DEF-05** | Compilation / C++20 | `context_switch_test.cpp` | `error: use of undeclared identifier 'serial'` | Missing namespace qualification `aryntra::kernel::serial` | **RESOLVED** |
| **DEF-06** | Compilation / C++20 | `context_switch_test.cpp` | `warning: increment of object of volatile-qualified type is deprecated [-Wdeprecated-volatile]` | Postfix increment `var++` on volatile integer in C++20 | **RESOLVED** |
| **DEF-07** | Types / API Contract | `context_switch_test.cpp` | `error: no member named 'allocate_thread' in 'ExecutionRegistry'` | Inaccurate test harness API assumption (`create_thread` vs `allocate_thread`) | **RESOLVED** |
| **DEF-08** | Runtime / Self-Test | `registry.cpp` | `[PANIC] Stage: EXECMGR_TEST, Reason: Execution subsystem self-test failed` | Legacy MS-03.3 assertion checked raw entry RIP instead of trampoline address | **RESOLVED** |
| **DEF-09** | Linking / Symbols | `thread.cpp` & `scheduler.cpp` | `ld.lld: error: duplicate symbol: aryntra_thread_exit_handler` | Function definition placed in both `thread.cpp` and `scheduler.cpp` | **RESOLVED** |
| **DEF-10** | Tooling / CLI | `tools/build.py` | `build.py: error: argument --target: invalid choice: 'context-switch-verify'` | Verification target string missing from argparse `choices` array | **RESOLVED** |
| **DEF-11** | Compilation / Include | `interrupts.cpp` | `error: no member named 'Scheduler' in namespace 'aryntra::execution'` | Substring replacement in update script mismatched relative include depth | **RESOLVED** |
| **DEF-12** | Architecture / Concurrency | `scheduler.cpp` | Interrupt re-entrancy during queue manipulation | Ready queue mutation lacked atomic interrupt masking (`InterruptGuard`) | **RESOLVED** |
| **DEF-13** | Architecture / ISR | `scheduler.cpp` | Memory unmapping in interrupt context during preemption | Deferred reclamation invoked inside ISR during `schedule()` | **RESOLVED** |
| **DEF-14** | Logic / Memory Leak | `scheduler.cpp` | Skipped reclaim entries discarded, leaking terminated stacks | Ring buffer array reset count to 0 without compacting remaining entries | **RESOLVED** |

---

## Detailed Root Cause Analysis & Remediations

### DEF-01: PowerShell Here-String Null-Byte Injection
- **Root Cause**: Windows PowerShell expands backticks inside double-quoted string literals `@" ... "@`. When writing assembly register names or markdown inline code, backticks injected null bytes (`0x00`) and corrupted text.
- **Remediation**: Standardized all PowerShell code-generation scripts on single-quoted here-strings (`@' ... '@`) and format operators (`-f`).
- **Validation**: Scanned all `docs/` and `kernel/` files with regex for `\x00` and `\x1b`; 0 byte defects detected.

### DEF-07: Execution Registry API Drift in Early Test Mock
- **Root Cause**: Early draft of `context_switch_test.cpp` assumed direct pointer-allocator methods (`allocate_thread`) rather than the transactional factory method `create_thread(task_id, ...)`.
- **Remediation**: Rebuilt test harness strictly on the authoritative MS-03.3 transactional API (`create_task` -> `create_thread`).
- **Validation**: Clean compilation and full regression passing across all test targets.

### DEF-08: Self-Test Assertion Failure after Entry Trampoline Introduction
- **Root Cause**: In MS-03.3, `initialize_thread_context` pointed `ctx.rip` directly to `ThreadEntryPoint`. In MS-04 (WP-02), `ctx.rip` points to `aryntra_thread_entry_trampoline`, while `entry` is stored in `ctx.r12` and `thread.entry_point`. The legacy self-test in `registry.cpp` asserted `ctx.rip == test_thread_entry`.
- **Remediation**: Updated `ExecutionRegistry::run_self_test()` to assert `ctx.rip == aryntra_thread_entry_trampoline`, `ctx.r12 == test_thread_entry`, and `thread1->entry_point == test_thread_entry`.
- **Validation**: `context-switch-verify` and `scheduler-verify` passed 100%.

### DEF-09: Duplicate Symbol `aryntra_thread_exit_handler`
- **Root Cause**: The C-linkage fallback handler `aryntra_thread_exit_handler` was declared in `thread.cpp` before the full scheduler was introduced, and then also defined in `scheduler.cpp`.
- **Remediation**: Removed temporary definition from `thread.cpp`, establishing `scheduler.cpp` as the sole canonical implementation invoking `Scheduler::instance().terminate_current_thread()`.
- **Validation**: Clean link step with `ld.lld`, zero symbol conflicts.

### DEF-11: Include Path Replacement Mismatch
- **Root Cause**: String replace pattern looked for `../../../include/...` instead of `../../include/...` in `interrupts.cpp`.
- **Remediation**: Applied exact relative path `#include "../../include/execution/scheduler.hpp"` with automated pattern verification.
- **Validation**: Clang++ compiled all 26 objects cleanly.

### DEF-12: Critical Section Protection in Scheduler
- **Root Cause**: Calling `schedule()`, `enqueue_ready()`, `block()`, or `terminate_current_thread()` without disabling hardware interrupts created a race condition where the LAPIC timer could fire mid-queue manipulation.
- **Remediation**: Implemented RAII `InterruptGuard` preserving `RFLAGS` on each thread's stack.
- **Validation**: Multi-worker preemption stress verification passed without queue corruption.

### DEF-13: Execution Context Guarding for Memory Teardown
- **Root Cause**: `process_deferred_reclamation()` unmaps virtual memory and frees PMM frames. Calling this from inside the timer ISR can cause re-entrancy issues.
- **Remediation**: Guarded `process_deferred_reclamation()` with `if (guard.were_enabled())` inside `schedule()` and executed periodically in the idle thread.
- **Validation**: PMM and VMM state remain strictly valid throughout preemption test.

### DEF-14: Deferred Reclamation Compaction Leak
- **Root Cause**: If a thread ID could not be immediately reclaimed (because it matched the currently running thread), resetting `m_deferred_count = 0` lost the ID, causing an execution stack leak.
- **Remediation**: Implemented array compaction (`m_deferred_reclaim[kept++] = tid`) retaining un-freed threads until the next cycle.
- **Validation**: `scheduler-verify` confirmed registry active thread count reduced from 4 to 2 after worker termination.