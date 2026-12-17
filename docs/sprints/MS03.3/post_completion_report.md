# Post-Milestone Report — MS-03.3: Task & Thread Foundation

**Project:** Aryntra OS (x86-64)
**Milestone:** MS-03.3 — Task & Thread Foundation
**Baseline:** Commit `4a0d128c` (merge of `feature/ms-03.2-kernel-heap`, content-identical to tag `v-M-03.2`)
**Completion Commit:** `03b026a` (WP-07 closure, branch `feature/ms-03.3-task-thread-foundation`)
**Audience:** Engineering (senior review)

---

## 1. Executive Summary

Milestone MS-03.3 delivered the kernel's execution-model foundation: the data structures, ownership rules, lifecycle semantics, and registry infrastructure required to represent tasks and threads as first-class kernel objects. This milestone deliberately stopped short of scheduling, context switching, and user-mode execution — its purpose was to establish a *correct and enforceable model* before any mechanism that depends on it is built.

All 23 acceptance criteria passed. The full verification suite — BIOS boot, UEFI boot, exception/APIC timer regression, and the aggregate CI target — is green on the merged result. The work landed in 21 files, +1958/−19 lines, across a single short-lived feature branch with no direct commits to `main`.

The central design commitment made this milestone: **an explicit, hierarchical ownership model with transactional creation**. Tasks own threads; threads own kernel stacks; the registry enforces the hierarchy and guarantees that any failed construction releases everything it acquired. This is the property that makes the subsequent scheduler milestone a consumer of infrastructure rather than a source of new invariants.

---

## 2. Scope and Objectives

### 2.1 In Scope

- Formal task/thread model documentation preceding any source change.
- Task and thread control blocks with strict lifecycle state machines.
- A dedicated, ABI-independent CPU context structure for threads.
- Kernel stack allocation built on the existing `KernelHeap`.
- A fixed-capacity execution registry with unique monotonic identifiers, transactional creation, and cascading destruction.
- Boot-time self-tests exercised through the normal verification harness.
- Full regression verification of everything that predated this milestone.

### 2.2 Explicitly Out of Scope

Deferring the following was a deliberate scoping decision, not an omission:

| Excluded Item | Rationale |
|:---|:---|
| Scheduler / run queues | Requires a stable thread model first; belongs to a follow-on milestone. |
| Context-switch assembly | Meaningless without a scheduling policy to drive it. |
| Preemption | Depends on both of the above plus interrupt-safe state transitions. |
| User-mode execution / process isolation | Requires address-space management and syscall infrastructure not yet present. |
| Syscalls, IPC, capabilities | Higher-level facilities built on the execution model. |
| SMP / multicore synchronization | Single-processor assumption retained; no locking primitives introduced. |
| Guard pages on kernel stacks | Would require unmapping interior pages of heap-owned regions or modifying VMM behavior — deferred (see §6.3). |

---

## 3. What Was Implemented

### 3.1 Architecture-Independent CPU Context (`arch::x86_64::ThreadContext`)

A new structure in `kernel/include/arch/x86_64/thread_context.hpp` defines the software-visible CPU context of a thread. It holds all general-purpose registers, `rip`, `rsp`, `rflags` (initialized to `0x202` — interrupts enabled), and the segment registers with kernel data/code selectors.

```cpp
struct alignas(16) ThreadContext {
    uint64_t r15, r14, r13, r12, rbx, rbp;
    uint64_t r11, r10, r9, r8, rax, rcx, rdx, rsi, rdi;
    uint64_t rip, rsp;
    uint64_t rflags;                    // 0x202
    uint16_t cs, ss, ds, es, fs, gs, reserved;
};
static_assert(sizeof(ThreadContext) == 160);
static_assert(alignof(ThreadContext) == 16);
```

Two properties are enforced at compile time, not by convention: the size is exactly 160 bytes and the alignment is exactly 16 bytes. These `static_assert`s are the contract any future context-switch assembly must satisfy — if the layout ever drifts, the build fails rather than producing a silent ABI break.

**Key design decision:** `ExceptionFrame` was *not* reused as the thread context. The exception frame is the hardware-defined layout produced by an interrupt; the thread context is a software-defined layout chosen for switchability. Conflating them would couple the execution model to the exception ABI permanently. The existing `ExceptionFrame` and the zero-allocation interrupt path were left completely untouched, and this was verified by the exception regression target rather than by inspection.

### 3.2 Task and Thread Control Blocks

`TaskControlBlock` (`kernel/include/execution/task.hpp`) carries a unique non-zero `uint64_t` identifier, a lifecycle state, a bounded name (16 bytes), and a fixed array of up to 8 owned thread IDs. It exposes `add_thread`, `remove_thread`, and `contains_thread` with explicit failure returns — no silent overflow.

`ThreadControlBlock` (`kernel/include/execution/thread.hpp`) carries its own monotonic ID, its owning task's ID, a lifecycle state, the `ThreadContext`, the `KernelStack`, and the entry point with its argument. A dedicated `initialize_thread_context()` helper seeds the context so the thread, when first scheduled in a future milestone, begins at its entry point with a valid stack pointer and interrupt-enabled flags.

Identifier discipline is strict: IDs are `uint64_t`, zero is reserved as the invalid sentinel, and allocation is monotonic — never reused. Monotonic non-reuse means a stale ID held anywhere in the system can never alias a live object; lookup of a destroyed ID fails cleanly instead of silently binding to a recycled slot.

### 3.3 Kernel Stack Management

`kernel/execution/stack.cpp` implements stack allocation on top of the existing `KernelHeap` — no new allocator, no new memory subsystem:

- **Base allocation** via `KernelHeap::kmalloc_aligned()` at 4 KiB alignment.
- **Stack top** computed and validated to be 16-byte aligned, satisfying the System V AMD64 ABI requirement that future compiled thread code will depend on.
- **Default size** 16 KiB, **minimum** 4 KiB; undersized requests are rejected at the API boundary.
- `validate_kernel_stack()` checks base, size, and top-alignment invariants, and is exercised by the self-test for every allocated stack.

Stacks are owned by their thread control block (`owned` flag) and released through the symmetric `free_kernel_stack()` path. There is no path in the system where a stack can be leaked by a failed or partial construction — see §3.5.

### 3.4 Lifecycle State Machines

Both object types have explicit state machines with **guarded transitions**:

```
Task:    Created → Active → Terminating → Terminated
Thread:  Created → Ready → Running ⇄ Blocked → Terminated
```

Every transition request passes through a legality check. Illegal transitions (e.g., `Created → Running`, resurrecting a `Terminated` thread) are rejected safely with an error log rather than clamped or ignored. This was directly demonstrated at boot by the self-test, which attempts deliberately invalid transitions and asserts their rejection. The value of this strictness is forward-looking: when preemption arrives, the scheduler will drive transitions from interrupt context, and an unguarded state machine would become a corruption vector.

### 3.5 Execution Registry — Ownership, Transactions, Teardown

`ExecutionRegistry` (`kernel/execution/registry.cpp`) is the milestone's core. It is a fixed-capacity, singleton registry (32 tasks, 64 threads) that enforces three properties:

**1. Hierarchical ownership.** A thread cannot exist without a task. Creating a thread requires a valid parent task ID; destroying a task cascades through its thread list, releasing every thread's stack and control block before the task itself is retired.

**2. Transactional creation.** Thread creation is an all-or-nothing sequence: allocate the stack, validate it, populate the control block, initialize the context, register the thread, attach the ID to the parent task. If *any* step fails — including exhaustion of the task's 8-thread capacity — every resource already acquired is released in reverse order and the operation returns failure with no residual state. There is no observable partially-constructed thread, ever. This was the single most important behavioral property to test, and it is covered by a dedicated self-test case plus a stress test: **10 iterations × 4 threads of create/destroy cycles with heap metrics compared before and after**, proving zero leakage.

**3. Fixed capacity by design.** The registry uses statically-sized arrays, not dynamic growth. This aligns with the kernel's existing zero-allocation-in-ISR invariant: registry operations never invoke an allocator on any path that could plausibly be reached from interrupt context later, and capacity exhaustion is a clean, deterministic failure rather than a fragmentation event.

### 3.6 Boot Integration and Self-Test

The execution manager initializes during the kernel boot sequence in `kernel/main.cpp`, after the heap is available and before the kernel declares itself operational. The boot emits structured serial markers for each verified property — task creation, thread creation with dynamic stacks, stack bounds and 16-byte top alignment, thread-to-task ownership, valid and invalid lifecycle transitions, transactional rollback, and the create/destroy stress cycle — culminating in `[STATUS] Aryntra execution foundation operational`. These markers are what the automated verification harness asserts, which means the self-test is part of CI, not a manual ritual.

---

## 4. How It Was Implemented — Process

The milestone was executed as eight work packages under a strict workflow: **investigate → propose → review → implement → verify → close**.

- **WP-00 — Baseline audit.** Before any design work, the existing kernel was audited: boot handoff, PMM/VMM, GDT/TSS/IDT, the exception-frame ABI, the APIC timer path, the heap, and the build/CI harness. The full suite was run against the baseline commit to establish a known-good reference. The audit produced `investigation_report.md` with transcripts, committed as `90c7399`.
- **WP-01 — Design proposal.** The complete task/thread model — structures, state machines, ownership rules, identifier discipline, capacity limits, and the transactional creation contract — was written and reviewed as `task_thread_model.md` (commit `fea2dfd`) *before any source file was touched*. This caught design questions at document cost rather than code cost.
- **WP-02…WP-06 — Incremental implementation.** Context structure, control blocks, stack manager, registry, boot integration, and self-test, in small verifiable steps on the feature branch.
- **WP-07 — Verification and closure.** Full suite re-run with transcripts archived, known limitations and technical decisions documented, architecture overview updated (commit `03b026a`).

Branch discipline held throughout: all work on `feature/ms-03.3-task-thread-foundation`, no direct commits to `main`, no force pushes, merged via a non-fast-forward merge commit and tagged `v-M-03.3`.

---

## 5. Problems Encountered and Mitigations

Three problems were hit during the milestone. None were architectural; all were caught and resolved within their work package, but each is recorded honestly because two of them are the kind of issue that recurs.

### 5.1 Host Toolchain Discovery — QEMU Location

**Problem.** The verification scripts initially assumed QEMU could be provisioned via `winget`, which was not present on the host. The build harness could not locate the emulator and the BIOS/UEFI verification targets could not run.

**Mitigation.** Rather than hard-coding an installer dependency, the scripts were changed to probe the standard installation directories (e.g., `C:\Program Files\qemu`) and add the located binary directory to the session `PATH`. This keeps the harness functional on hosts where QEMU was installed by any method, and removed any dependency on a specific package manager.

**Lesson.** Verification infrastructure should probe and adapt before it attempts to install. Assuming a provisioning tool exists is itself a portability bug.

### 5.2 PowerShell Operator Precedence in Verification Scripts

**Problem.** A condition written as `if (Test-Path "C:\Program Files\qemu" -and …)` failed with a parameter-binding error: PowerShell parses `-and …` as arguments to `Test-Path`, not as part of a boolean expression.

**Mitigation.** All compound conditions were rewritten with explicit parenthesization: `if ((Test-Path …) -and (…))`. The affected blocks were re-run and passed.

**Lesson.** PowerShell's argument-mode parsing makes unparenthesized compound conditions a systematic hazard, not a one-off typo. Any future scripting in this repository should parenthesize every subexpression in a conditional by default.

### 5.3 Return-Type Mismatch in Stack Deallocation

**Problem.** `free_kernel_stack()` initially returned the result of `memory::kfree(ptr)`. Clang++ rejected it: `cannot initialize return object of type 'bool' with an rvalue of type 'void'` — the free function returns nothing, so the stack API could not honestly report success or failure.

**Mitigation.** The implementation was changed to call `KernelHeap::instance().deallocate(ptr)`, which returns `bool`, so the result now propagates truthfully up the call chain. This matters beyond silencing the compiler: the transactional rollback path in the registry consumes this return value, and a `void`-returning free would have forced rollback to *assume* success — precisely the kind of silent assumption that turns a failed cleanup into a leak.

**Lesson.** Propagating honest status through resource-release paths is not optional in a kernel that promises transactional semantics; the type system was used to enforce it rather than document it.

---

## 6. Verification Results and Known Limitations

### 6.1 Verification Results

All executed on QEMU x86-64 against the merged result:

| Target | Result | Duration |
|:---|:---:|:---:|
| `python tools/build.py --target all` | **PASS** (exit 0) | 36 s |
| `python tools/build.py --target boot-verify` (BIOS) | **PASS** (exit 0) | 15 s |
| `python tools/build.py --target uefi-verify` | **PASS** (exit 0) | 8 s |
| `python tools/build.py --target exception-verify` | **PASS** (exit 0) | 7 s |

The exception target additionally confirms the two preservation guarantees this milestone was forbidden to break: the `ExceptionFrame` ABI is untouched, and the interrupt/exception path remains allocation-free. The heap self-tests from MS-03.2 continue to pass, and the new execution self-test's before/after heap metrics confirm no leakage across repeated create/destroy cycles. Full serial transcripts are archived under `docs/sprints/MS03.3/`.

### 6.2 Acceptance Criteria

All 23 acceptance criteria (AC-01 through AC-23) passed, covering: baseline verification, model documentation, control block implementation, context layout validation, ABI preservation, heap-backed stacks, alignment guarantees, explicit ownership, lifecycle enforcement, invalid-transition rejection, identifier discipline, registry operations, transactional rollback, stress-tested leak freedom, ISR allocation-freedom, memory-management regression, BIOS and UEFI boot, exception/APIC regression, CI, documentation, and reproducibility.

### 6.3 Known Limitations

Recorded in `known_limitations.md`; the material ones:

1. **No guard pages on kernel stacks.** Guard pages would require either reserving interior pages of heap-owned regions for unmapping or extending VMM behavior. Neither was justified for a foundation milestone. A stack overflow currently corrupts adjacent heap memory rather than faulting. This is the most significant known limitation and is the first candidate for hardening in a follow-on milestone.
2. **Fixed capacities** (32 tasks, 64 threads, 8 threads/task). Sufficient for the kernel's current needs; growth policy is a future decision informed by actual usage.
3. **Single-processor assumption.** No locking; all registry operations assume they are not concurrently entered. SMP will require synchronization review of every registry path.
4. **No runnable threads yet.** Threads can be created and their contexts initialized, but nothing schedules or switches to them. `Running`/`Blocked` states are defined and guarded but only exercised in test transitions.

---

## 7. Assessment and Forward Look

MS-03.3 delivered what it promised and, equally important, *did not deliver what it excluded*. The discipline of writing the model document before the code, and of refusing to let scheduling concerns leak into the foundation, produced a layer with crisp contracts: compile-time-enforced context layout, transactional creation with provable rollback, hierarchical teardown, and state machines that reject misuse instead of absorbing it.

The direct follow-on work, in dependency order:

1. **Stack guard pages / VMM hardening** — close the most significant known limitation.
2. **Context-switch assembly** — now possible against a frozen, asserted 160-byte layout.
3. **Round-robin scheduler on the APIC timer** — consuming the registry and the `Ready ⇄ Running ⇄ Blocked` transitions this milestone guarded.
4. **Idle and kernel-init threads** — first real inhabitants of the model.

The foundation holds. The next milestone builds mechanism on top of it, which is exactly the position this milestone existed to create.

---

*Artifacts: `task_thread_model.md`, `technical_decisions.md`, `verification_report.md`, `sprint_completion_report.md`, `known_limitations.md` under `docs/sprints/MS03.3/`; verification transcripts archived alongside. Tag: `v-M-03.3`.*