# MS-04 Requirements, Lifecycle & Architecture (RLA) Ledger

## 1. Requirements Compliance Ledger

| Req ID | Requirement Description | Implementation Artifact | Verification Target | Status |
| :--- | :--- | :--- | :--- | :---: |
| **REQ-01** | Dedicated Context Switch Assembly Primitive (`aryntra_context_switch`) saving callee-saved registers (`rbx, rbp, r12, r13, r14, r15`), swapping RSP, and managing stack alignment | `kernel/arch/x86_64/context_switch.asm`<br>`kernel/include/arch/x86_64/context_switch.hpp` | `context-switch-verify` | **VERIFIED** |
| **REQ-02** | Initial Thread Entry Trampoline (`aryntra_thread_entry_trampoline`) executing `sti`, passing argument in `RDI`, and safely calling exit handler on completion | `kernel/arch/x86_64/context_switch.asm`<br>`kernel/execution/thread.cpp` | `context-switch-verify`<br>`scheduler-verify` | **VERIFIED** |
| **REQ-03** | Single-CPU Round-Robin Scheduler (`Scheduler`) managing runnable threads in bounded FIFO queue without heap allocation | `kernel/include/execution/scheduler.hpp`<br>`kernel/execution/scheduler.cpp` | `scheduler-verify` | **VERIFIED** |
| **REQ-04** | Execution Registry Integration: reuse existing `ExecutionRegistry` TCB instances without duplicate IDs or secondary registries | `kernel/execution/scheduler.cpp`<br>`kernel/execution/registry.cpp` | `scheduler-verify` | **VERIFIED** |
| **REQ-05** | Kernel Idle Thread executing low-power `sti; hlt` loop when all ready queues are empty | `kernel/execution/scheduler.cpp` (`kernel_idle_thread_entry`) | `scheduler-verify`<br>`preemption-verify` | **VERIFIED** |
| **REQ-06** | Deferred Stack Reclamation: terminated thread stacks queued and reclaimed only when executing on a different thread stack | `kernel/execution/scheduler.cpp` (`process_deferred_reclamation`) | `scheduler-verify` | **VERIFIED** |
| **REQ-07** | Timer-Driven Preemption via Local APIC periodic interrupt (vector `0x30`) without heap allocation or blocking operations inside ISR | `kernel/arch/x86_64/interrupts.cpp`<br>`kernel/execution/scheduler.cpp` | `preemption-verify` | **VERIFIED** |

---

## 2. Thread Lifecycle State Transition Matrix

```text
   +---------------------------------------------+
   |                                             |
   v                                             |
[ Created ] ---> [ Ready ] <=======> [ Running ] --+---> [ Terminated ]
^ |
| v
+------------- [ Blocked ]

```

### Invariant Rules:

1. **Creation**: New threads are allocated via `ExecutionRegistry::create_thread()`, initialized with an owned `KernelStack`, and placed in `Created` state.
2. **Scheduling**: When enqueued into `Scheduler::enqueue_ready()`, state transitions to `Ready`.
3. **Dispatch**: When `Scheduler::schedule()` selects a thread, its state transitions to `Running`.
4. **Preemption / Yield**: When preempted or calling `yield()`, state transitions from `Running` to `Ready` and is appended to the tail of the ready ring buffer.
5. **Blocking**: When calling `block()`, state transitions from `Running` to `Blocked`. The thread is removed from the ready queue until `unblock()` transitions it back to `Ready`.
6. **Termination**: When exiting or calling `terminate_current_thread()`, state transitions to `Terminated`. Thread stack destruction is deferred to `process_deferred_reclamation()` to prevent active stack destruction.
7. **No Resurrection**: Any transition out of `Terminated` is rejected by `validate_thread_transition()`.

---

## 3. Architecture & ABI Alignment Invariants

1. **System V AMD64 ABI Callee-Saved Set**: `RBX`, `RBP`, `R12`, `R13`, `R14`, `R15`.
2. **Stack Alignment Contract**:
* Stack pointer (`RSP`) must satisfy `(RSP & 0xF) == 0` prior to executing a `call` instruction.
* When entering a thread via `aryntra_thread_entry_trampoline`, the initial stack offset is aligned such that the subsequent `call` maintains 16-byte alignment.


3. **Interrupt Context Preservation**:
* Hardware pushes `SS`, `RSP`, `RFLAGS`, `CS`, `RIP` on interrupt entry.
* `isr_common_stub` preserves all general-purpose registers (`RAX` through `R15`) in `ExceptionFrame`.
* Local APIC EOI is acknowledged before scheduling dispatch, ensuring no interrupt lockout occurs across context switches.