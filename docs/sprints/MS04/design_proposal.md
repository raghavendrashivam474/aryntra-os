# MS-04 Design Proposal: Preemptive Scheduling & Context Switching Architecture

- **Milestone:** MS-04
- **Working Branch:** `feature/ms-04-preemptive-scheduling`
- **Author:** Aryntra OS Engineering Team
- **Status:** PROPOSED & REVIEW READY (WP-01)

---

## 1. Architectural Model & Goals

MS-04 bridges the gap between static kernel descriptors and live CPU multi-threading.
The milestone introduces:
1. An x86-64 assembly context-switch primitive (`aryntra_context_switch`).
2. An initial execution trampoline (`aryntra_thread_entry_trampoline`) satisfying System V AMD64 ABI alignment.
3. A single-CPU Round-Robin Scheduler (`Scheduler`) operating over the existing `ExecutionRegistry`.
4. A dedicated Kernel Idle Thread (`idle_thread`) executing `hlt` in a low-power loop.
5. Timer-driven preemption hooked cleanly into LAPIC timer IRQ vector `0x30`.
6. Safe deferred reclamation of terminated thread resources.

---

## 2. Component Design

### Section A: Context Switching Primitive

#### A.1 Saved CPU State & Register Contract
Under the System V AMD64 ABI:
- **Callee-saved registers:** `rbx`, `rsp`, `rbp`, `r12`, `r13`, `r14`, `r15`.
- **Caller-saved registers:** `rax`, `rcx`, `rdx`, `rsi`, `rdi`, `r8`, `r9`, `r10`, `r11`.

When switching between threads cooperatively:
1. `aryntra_context_switch(ThreadContext* prev_ctx, const ThreadContext* next_ctx)`:
   - `RDI` = pointer to outgoing `ThreadContext`
   - `RSI` = pointer to incoming `ThreadContext`
2. Saves callee-saved registers (`r15`, `r14`, `r13`, `r12`, `rbx`, `rbp`) into `prev_ctx`.
3. Records outgoing `RSP` and return address into `prev_ctx->rsp` and `prev_ctx->rip`.
4. Loads incoming callee-saved registers, `RSP`, and `RDI` from `next_ctx`.
5. Jumps to or returns into `next_ctx->rip`.

#### A.2 First-Time Thread Execution (Trampoline)
For a freshly created thread:
- `context.rip` is set to `reinterpret_cast<uint64_t>(aryntra_thread_entry_trampoline)`.
- `context.r12` = entry point function pointer.
- `context.r13` = entry argument pointer.
- `context.rsp` = aligned top of thread stack (16-byte aligned).

`aryntra_thread_entry_trampoline`:
```nasm
global aryntra_thread_entry_trampoline
aryntra_thread_entry_trampoline:
    ; Subsystem ensures interrupts are enabled for new thread
    sti
    ; System V AMD64 ABI: RDI = 1st argument
    mov rdi, r13
    call r12
    ; If entry point returns, invoke thread exit handler
    call aryntra_thread_exit_handler
    ; Unreachable safety halt
.hang:
    cli
    hlt
    jmp .hang

```

#### A.3 Stack Alignment

System V AMD64 ABI requires `(RSP + 8)` to be a multiple of 16 prior to a `call` instruction.

* The initial stack top allocated by `KernelStack` is 4096-byte (and thus 16-byte) aligned.
* The trampoline and switch routines carefully preserve 16-byte alignment before invoking C++ functions.

---

### Section B: Interrupt Integration & Preemption

#### B.1 Preemption Flow in LAPIC Timer ISR

1. LAPIC timer fires on vector `0x30`.
2. Hardware pushes `SS`, `RSP`, `RFLAGS`, `CS`, `RIP`.
3. `irq_stub_48` pushes dummy error code `0`, vector `48`, and jumps to `irq_common_stub`.
4. `irq_common_stub` pushes `RAX..R15`, creating a complete 176-byte `ExceptionFrame` on the current thread's kernel stack.
5. `irq_dispatcher` is called:
* Increments tick count.
* Invokes `LapicTimer::handle_tick()`.
* Sends EOI to Local APIC.
* If the scheduler is initialized and preemption is enabled:
* Checks if a scheduling slice has expired.
* Calls `Scheduler::instance().on_timer_tick(frame)`.




6. When `irq_dispatcher` returns, `irq_common_stub` restores registers and executes `iretq`.

#### B.2 Zero-Allocation & Bounded ISR

The timer ISR path never invokes dynamic heap allocation (`kmalloc` / `kfree`) or blocking primitives. It only updates bounded internal counters and performs atomic queue manipulations.

---

### Section C: Scheduler Model & State Machine

#### C.1 Structure & Invariants

* **Class:** `aryntra::execution::Scheduler` (Singleton).
* **Ready Queue:** Bounded circular ring buffer / array of `ThreadId` with capacity `MAX_REGISTRY_THREADS = 64`.
* **Current Thread:** `ThreadId m_current_thread_id`.
* **Idle Thread:** `ThreadId m_idle_thread_id`.
* **Policy:** Round-Robin with quantum-based time slices (e.g., 1 tick per slice in tests).

#### C.2 Lifecycle Transitions

* `ThreadState::Created` -> `ThreadState::Ready` (on enqueue).
* `ThreadState::Ready` -> `ThreadState::Running` (on dispatch).
* `ThreadState::Running` -> `ThreadState::Ready` (on timer preemption / yield).
* `ThreadState::Running` -> `ThreadState::Blocked` (on waiting on resource).
* `ThreadState::Blocked` -> `ThreadState::Ready` (on unblock).
* `ThreadState::Running` -> `ThreadState::Terminated` (on thread exit).

---

### Section D: Deferred Reclamation & Concurrency

#### D.1 Deferred Stack Reclamation (Zombie Ledger)

When a thread terminates:

1. It marks its state as `ThreadState::Terminated`.
2. It registers its `ThreadId` in a deferred reclamation slot: `m_zombie_thread_id`.
3. It immediately switches to the next runnable thread or idle thread.
4. The newly switched-to thread (or idle loop) checks `m_zombie_thread_id` and safely calls `ExecutionRegistry::instance().destroy_thread(zombie_id)`.

This guarantees that no thread ever unmaps or frees its own active stack.

---

### Section E: Address Space & Kernel Execution Scope

All MS-04 threads execute in ring 0 within the existing kernel page tables (PML4 `CR3` active). No user-space or separate `CR3` address spaces are introduced in MS-04.