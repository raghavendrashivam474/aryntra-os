# MS-04 Investigation Report: Preemptive CPU Scheduling & Context Switching Foundation

- **Milestone:** MS-04
- **Working Branch:** `feature/ms-04-preemptive-scheduling`
- **Baseline Tag:** `v-M-03.4`
- **Baseline Commit:** `c741c2e3be29ce4eb9c033de330aa25510c3bd69`
- **Status:** COMPLETED (WP-00)

---

## 1. Executive Summary

This investigation establishes the baseline architectural inventory for **MS-04: Preemptive CPU Scheduling & Context Switching** in Aryntra OS. Prior milestones (MS-02.1 through MS-03.4) delivered boot-to-kernel execution across BIOS/UEFI, CPU descriptor structures (GDT, TSS, IDT), page fault exception dispatching, Local APIC and I/O APIC interrupt routing, periodic hardware timer delivery, dynamic heap allocation, guarded kernel stack allocation within a dedicated 256 MiB virtual reservation, and transactional task/thread registries.

Threads currently exist as static data structures inside `ExecutionRegistry`. They cannot independently receive CPU execution or yield time. MS-04 implements the CPU context switch primitive and preemptive scheduler to transition Aryntra OS into a multi-threaded executing operating system.

---

## 2. Baseline Verification Evidence

All existing automated verification suites were executed against clean baseline commit `c741c2e` with zero modifications. Transcripts are archived in `docs/sprints/MS04/baseline-verification/`:

| Target Suite | Description | Result |
| :--- | :--- | :--- |
| `boot-verify` | BIOS Boot, PMM/VMM, Heap, GDT/TSS/IDT, LAPIC Timer (4 ticks), Execution Registry self-tests | **PASS** |
| `uefi-verify` | UEFI/OVMF Boot parity with BIOS subsystem validation | **PASS** |
| `exception-verify` | Controlled Supervisor Write #PF at `0xFFFFDEADBEEF0000`, architectural triage, clean halt | **PASS** |
| `stack-guard-verify` | Controlled Stack Guard #PF at `0xFFFFB00000000FF8`, slot 0 attribution, thread 0 ownership, clean halt | **PASS** |

---

## 3. Existing Architecture & Protected Contracts

### 3.1 Execution Infrastructure (MS-03.3 / MS-03.4)
- **TaskControlBlock (`kernel/include/execution/task.hpp`):**
  - Identifiers: `TaskId` (monotonic non-zero, uint64_t).
  - States: `Created`, `Active`, `Terminating`, `Terminated`.
  - Max Tasks: `MAX_REGISTRY_TASKS = 32`. Max Threads/Task: `MAX_THREADS_PER_TASK = 8`.
- **ThreadControlBlock (`kernel/include/execution/thread.hpp`):**
  - Identifiers: `ThreadId` (monotonic non-zero, uint64_t).
  - States: `Created`, `Ready`, `Running`, `Blocked`, `Terminated`.
  - Embedded structures: Value-embedded `ThreadContext context` and `KernelStack stack`.
  - Entry point ABI: `using ThreadEntryPoint = void (*)(void* arg)`.
- **ThreadContext (`kernel/include/arch/x86_64/thread_context.hpp`):**
  - **Frozen contract:** 160 bytes, 16-byte alignment.
  - Layout: `r15` (0), `r14` (8), `r13` (16), `r12` (24), `rbx` (32), `rbp` (40), `r11` (48), `r10` (56), `r9` (64), `r8` (72), `rax` (80), `rcx` (88), `rdx` (96), `rsi` (104), `rdi` (112), `rip` (120), `rsp` (128), `rflags` (136), `cs` (144), `ss` (146), `ds` (148), `es` (150), `fs` (152), `gs` (154), `reserved` (156).
  - Invariants: `static_assert(sizeof(ThreadContext) == 160)`, `alignof(ThreadContext) == 16`.
- **KernelStack (`kernel/include/execution/stack.hpp` / ADR-0005):**
  - Base: `0xFFFFB00000000000` (PML4 index 352).
  - Slot Capacity: 64 slots (`MAX_STACK_SLOTS = 64`), matching `MAX_REGISTRY_THREADS = 64`.
  - Slot Size: 64 KiB (16 pages). Page 0 is an unmapped guard page. Usable stack is 16 KiB default (4 pages).
  - Guard Page #PF triage: Handled via CR2 range check `[STACK_VIRTUAL_BASE .. + 256 MiB)`.

### 3.2 CPU, Interrupt & Timer Subsystem (MS-02.4 / MS-03.1)
- **GDT / TSS (`kernel/arch/x86_64/gdt.cpp`, `tss.cpp`):**
  - Kernel Code Selector: `0x08` (GDT index 1).
  - Kernel Data Selector: `0x10` (GDT index 2).
  - TSS Selector: `0x28` (GDT index 5).
  - IST1: Configured exclusively for Double Fault (`#DF`, vector 8) at dedicated 16 KiB buffer.
  - IRQs & General Exceptions: Execute on the **current active RSP** (no IST switch).
- **ExceptionFrame (`kernel/include/arch/x86_64/exception_frame.hpp`):**
  - **Frozen contract:** 176 bytes, packed.
  - Layout: `r15..rax` (120 bytes, pushed by asm), `vector` (8), `error_code` (8), `rip` (8), `cs` (8), `rflags` (8), `rsp` (8), `ss` (8).
  - Used strictly by `exception_dispatcher` and `irq_dispatcher`.
- **IRQ Entry / Return (`kernel/arch/x86_64/interrupt_stubs.asm`):**
  - Stubs 32–255 push dummy error code `0`, push vector `32..255`, jump to `irq_common_stub`.
  - `irq_common_stub`: Pushes `rax..r15`, clears DF (`cld`), sets `rdi = rsp`, calls `irq_dispatcher`.
  - On return: Pops `r15..rax`, removes vector/error_code (`add rsp, 16`), executes `iretq`.
- **LAPIC Timer (`kernel/arch/x86_64/timer/lapic_timer.cpp`):**
  - Vector: `0x30` (48 decimal).
  - Handler: Registered in `g_irq_handlers[0x30]` via `set_irq_handler`.
  - Handler action: Non-blocking `m_ticks++`.
  - EOI: Local APIC EOI register (`0xFEE000B0`) written at line 325 of `irq_dispatcher` *after* handler invocation.

---

## 4. Key Architectural Findings & Risk Analysis

### Finding 1: Distinct ABI Contracts between Interrupts and Cooperative Context Switches
- `ExceptionFrame` (176 bytes) represents the hardware + interrupt stub state when preempted asynchronously.
- `ThreadContext` (160 bytes) represents the complete architectural state of a thread.
- System V AMD64 ABI Callee-Saved registers: `rbx`, `rsp`, `rbp`, `r12`, `r13`, `r14`, `r15`.
- System V AMD64 ABI Caller-Saved registers: `rax`, `rcx`, `rdx`, `rsi`, `rdi`, `r8`, `r9`, `r10`, `r11`.
- Cooperative switching between threads only requires saving and restoring callee-saved registers and switching RSP.
- Preemptive switching in the timer interrupt operates over the already-saved `ExceptionFrame` on the interrupted thread's stack.

### Finding 2: Deferred Stack Reclamation Hazard
- When a thread enters `ThreadState::Terminated`, it is currently executing on its own kernel stack.
- Calling `free_kernel_stack()` immediately while executing on that stack causes an immediate unmap/guard violation or corruption.
- Solution: Implement a deferred reclamation ledger where the next running thread or idle thread safely frees the terminated thread's stack.

### Finding 3: Zero-Allocation and Non-Blocking Interrupt Path
- `irq_dispatcher` runs with interrupts disabled in CPU hardware (interrupt gate clears IF).
- The timer handler cannot call heap allocations, lock blocking mutexes, or perform heavy registry mutations.
- Preemption decisions in the timer ISR must be bounded and strictly non-blocking.

---

## 5. Protected Invariants Inventory

The following structures and files are protected against casual modification:
1. `ThreadContext` (160 bytes, 16-byte aligned).
2. `ExceptionFrame` (176 bytes, packed).
3. Stack virtual base `0xFFFFB00000000000`, slot size 64 KiB, guard page layout.
4. LAPIC Vector `0x30` assignment.
5. PMM/VMM paging and heap allocator boundaries.
6. GDT/TSS selector layouts (`0x08` code, `0x10` data, `0x28` TSS).

---

## 6. WP-00 Acceptance Gate Sign-Off

- [x] Tag `v-M-03.4` checked out and proven clean.
- [x] Feature branch `feature/ms-04-preemptive-scheduling` created.
- [x] Full baseline test suite passed and transcripts archived.
- [x] Execution, memory, interrupt, and timer sources audited.
- [x] Investigation report delivered and verified.