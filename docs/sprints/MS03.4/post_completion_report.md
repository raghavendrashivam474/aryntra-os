# MS-03.4 Post Completion Report
## Kernel Stack Guard Pages & VMM Hardening

**Milestone:** MS-03.4 — Kernel Stack Guard Pages & VMM Hardening  
**Baseline:** `v-M-03.3` (`867338cf1c2c5aeb0ece5f0fcd79fa7e55766a53`)  
**Branch:** `feature/ms-03.4-stack-guard-pages`  
**Decision Record:** ADR-0005 — Dedicated PMM-Backed Kernel Stack Regions with Guard Pages  
**Date:** 2026-12-22  
**Status:** COMPLETE / VERIFIED / CLOSED  
**Target Platform:** x86-64 Freestanding (Clang++ / ld.lld / NASM / Limine 8.7.0 / QEMU)

---

## 1. Executive Summary

MS-03.4 closes a concrete security and correctness gap in the execution foundation delivered in MS-03.3. Previously, every dynamically allocated kernel thread stack was carved out of the kernel dynamic heap. A downward stack overflow on such a stack did not fault — it silently wrote into adjacent heap blocks, producing delayed, non-deterministic corruption that is nearly impossible to triage.

This milestone re-architects kernel stack allocation end to end:

1. **Kernel stacks are no longer heap allocations.** They are first-class memory objects backed directly by Physical Memory Manager (PMM) frames and mapped by the Virtual Memory Manager (VMM).
2. **A dedicated, collision-safe virtual address window** (PML4 entry 352, `0xFFFFB00000000000`, 256 MiB) now hosts all dynamic kernel stacks in fixed 64 KiB slots.
3. **Every stack carries an unmapped 4 KiB lower guard page.** Any overflow past the stack's usable base triggers an immediate, attributable CPU page fault instead of silent corruption.
4. **The Vector 14 (`#PF`) handler now performs bounded, zero-allocation stack-guard triage** — identifying the violation, the stack slot, and the owning thread before the kernel executes its deterministic panic halt.

All 28 acceptance criteria (AC-01 through AC-28) passed. Zero regressions were introduced into PMM, VMM, heap, descriptor, interrupt, timer, or execution-registry subsystems, verified across BIOS (SeaBIOS) and UEFI (OVMF) boot paths.

---

## 2. Problem Statement (Why This Milestone Existed)

### 2.1 Pre-MS-03.4 Stack Architecture

Under MS-03.3, `allocate_kernel_stack()` delegated to `kmalloc_aligned()`:

- Stack memory came from the contiguous heap backing regions in PML4 320 (`0xFFFFA00000000000`, 1 GiB heap window).
- The heap's boundary-tag free-list allocator has no concept of per-object hardware protection. Every heap page is mapped `PRESENT | WRITABLE`.
- A thread overflowing its stack wrote directly into neighboring heap allocations (boundary tags, free-list links, unrelated kernel objects). The fault surfaced much later — as a corrupted allocator, a nonsense pointer dereference, or silent data destruction.

### 2.2 Security and Debuggability Impact

| Property | Heap-backed stack (before) | Guarded stack (after) |
| :--- | :--- | :--- |
| Overflow detection | None (silent corruption) | Immediate `#PF` at guard page |
| Fault attribution | None | Slot index + owning thread ID |
| Memory ownership | Implicit (heap block) | Explicit physical-frame ledger |
| Corruption blast radius | Entire heap window | Trapped at the faulting stack |
| Failure mode | Delayed, non-deterministic | Deterministic panic with full register state |

---

## 3. What Was Implemented

### 3.1 Dedicated Stack Virtual-Address Window (ADR-0005)

A full audit of existing virtual-address reservations (WP-01) confirmed the PML4 layout:

| PML4 Index | Range | Owner |
| :--- | :--- | :--- |
| `0–255` | User space | Unmapped |
| `256` | `0xFFFF800000000000` | Limine HHDM |
| `288` | `0xFFFF900000000000` | VMM scratch self-test |
| `320` | `0xFFFFA00000000000` | Kernel dynamic heap (1 GiB) |
| **`352`** | **`0xFFFFB00000000000` (256 MiB)** | **Kernel Stack Region (MS-03.4)** |
| `445` | `0xFFFFDEADBEEF0000` | Controlled `#PF` test address |
| `510` | `0xFFFFFFFF70000000` | MMIO (APIC/IOAPIC) |
| `511` | `0xFFFFFFFF80000000` | Kernel ELF + static boot stack |

The stack window is subdivided into **64 fixed slots of 64 KiB** (`MAX_STACK_SLOTS = 64`, total live span 4 MiB). Per slot `i`:

`Slot Base = 0xFFFFB00000000000 + (i * 0x10000)`

```text
[Slot Base, Slot Base + 0x1000)                  Guard Page — 4 KiB, PTE = 0 (unmapped)
[Slot Base + 0x1000, +0x1000 + usable_size)     Usable Stack — default 16 KiB (4 pages),
                                                mapped PRESENT | WRITABLE
[... remainder of 64 KiB slot ...)               Cushion — unmapped

```

Alignment invariants are preserved exactly: usable base is 4 KiB page-aligned; usable top (`base + 0x1000 + usable_size`) is 16-byte aligned per the SysV AMD64 ABI. The frozen 160-byte `ThreadContext` layout was not touched.

### 3.2 Enhanced Stack Descriptor (`kernel/include/execution/stack.hpp`)

```cpp
struct KernelStack {
    void*    base{nullptr};                 // Usable base (page-aligned)
    size_t   size{0};                       // Usable size in bytes
    void*    top{nullptr};                  // Initial RSP (16-byte aligned)
    void*    guard_page{nullptr};           // Unmapped guard page address
    uint32_t slot_index{INVALID_STACK_SLOT};
    bool     owned{false};
    uint64_t frames[MAX_STACK_PAGES]{0};    // Physical-frame ownership ledger
    size_t   frame_count{0};
    bool is_valid() const;
    void reset();
};

```

The `frames[]` ledger makes physical ownership explicit and enumerable: every frame handed to a stack is recorded at allocation and returned to the PMM at destruction — never released while a live mapping refers to it.

### 3.3 Transactional PMM/VMM Stack Allocator (`kernel/execution/stack.cpp`)

`allocate_kernel_stack()` now performs a strict transactional sequence:

1. Acquire slot from a static 64-entry slot bitmap (`acquire_free_slot()`).
2. Allocate physical frames from the PMM, one per usable page, recording each in the ledger.
3. Map each usable page via `vmm_map_page()` with `PRESENT | WRITABLE`.
4. Leave the guard page unmapped — no PTE is ever installed for it.
5. On any failure at any step, roll back in exact reverse: unmap mapped pages (`invlpg` per page), free ledger frames to the PMM, release the slot. No partial state escapes.

`free_kernel_stack()` enforces the ordering contract: unmap + TLB invalidate first, then release physical frames, then release the slot. A physical frame is never freed while a valid virtual mapping still references it.

### 3.4 Registry Integration (`kernel/execution/registry.cpp`)

* `create_thread()` registers stack ownership (`register_stack_thread_owner(slot_index, thread_id)`) before committing the thread descriptor, so the fault handler can attribute any subsequent guard fault.
* The execution self-test was extended to verify, per allocated stack:
* the guard page address translates to no mapping (`PTE = 0`),
* the usable base translates to exactly the physical frame recorded in the ledger,
* alignment and bounds invariants hold.


* The repeated create/destroy cycle stress test confirms frames, mappings, and slots are fully recycled with no leaks.

### 3.5 Zero-Allocation Fault Triage (`kernel/arch/x86_64/interrupts.cpp`)

The Vector 14 handler was extended with a bounded, allocation-free pre-check against the static slot metadata table — no heap allocation, no registry mutation, no locks, `O(64)` worst case over a static array:

```cpp
uint64_t guard_tid = 0;
uint32_t guard_slot = 0;
if (aryntra::execution::check_stack_guard_violation(cr2, guard_tid, guard_slot)) {
    write_line("[FAULT] TYPE=KERNEL_STACK_GUARD");
    write_str("[FAULT] ADDRESS=");    write_hex64(cr2);   write_line("");
    write_str("[STACK] THREAD_ID=");  write_u64(guard_tid); write_line("");
    write_str("[STACK] SLOT=");       write_u64(guard_slot); write_line("");
    write_line("[STACK] GUARD_VIOLATION=CONFIRMED");
}

```

Crucially, non-stack faults are untouched: the generic `#PF` path (e.g., the MS-02.4 controlled fault at `0xFFFFDEADBEEF0000`) produces byte-identical diagnostics to baseline (AC-19 verified).

### 3.6 Controlled Verification Target (`kernel/main.cpp`, `tools/build.py`)

A compile-time-gated probe writes directly into slot 0's guard page, and a new orchestration target automates end-to-end proof:

* `kernel/main.cpp`: `#ifdef ARYNTRA_TEST_STACK_GUARD` — volatile write to `0xFFFFB00000000FF8`.
* `tools/build.py`: new `--target stack-guard-verify` builds a dedicated test ELF/image, boots it in QEMU with serial capture, and validates 15 required markers (fault type, CR2, slot attribution, panic sequence). Integrated into `--target all` as the fourth automated suite.

---

## 4. Problems Encountered and Mitigations

### 4.1 Heap-Carved Guard Pages Are Architecturally Unsound (Design Fork)

* **Problem.** The initial design candidate (Option A) carved unmapped 4 KiB guard holes directly inside the heap's contiguous 2 MiB backing regions. Investigation showed this violates the heap allocator's core invariants: boundary-tag coalescing assumes contiguous free spans, the splitting logic assumes any sub-region can be returned to the free list, and the heap page ledger assumes every backing page is mapped. Carving permanent unmapped holes would corrupt all three.
* **Mitigation.** Rejected Option A after documented evaluation (WP-02) and adopted Option B — fully decoupled PMM-backed stack regions in a dedicated PML4 window, formalized as ADR-0005. This left the heap allocator completely untouched (a hard user constraint) and gave stacks first-class VMM control. No dual ownership mechanism was left behind: `stack.cpp` no longer references the heap at all.

### 4.2 First Verification Run Timed Out Before the Fault

* **Problem.** The first `stack-guard-verify` execution failed with all 15 markers missing. The serial log showed the kernel had only reached early PMM initialization when QEMU was killed. Root cause: the new verification function inherited the 5-second timeout used by the MS-02.4 exception suite, but the MS-03.4 boot path now includes heap init, APIC/timer bring-up, and the full execution-registry self-test battery — the fault injection point is reached at roughly 8–10 seconds.
* **Mitigation.** Raised the verification timeout to 15 seconds, matching `boot-verify`. Re-ran: full marker set detected, suite green. This is a tooling-calibration issue, not a kernel defect — but it is now documented so future suites budget timeout against actual boot-path depth.

### 4.3 Thread Attribution Read `THREAD_ID=0`, Not `1`

* **Problem.** The first passing run emitted `[STACK] THREAD_ID=0`, while the expected marker was `1`. Investigation confirmed the behavior is architecturally correct: the fault is injected from `main.cpp` executing on the static boot stack (PML4 511), not inside a registry-created thread. Slot 0's owner field is therefore legitimately uninitialized (`0`) — no dynamic thread owns that slot at fault time.
* **Mitigation.** Corrected the verification expectation to `THREAD_ID=0` rather than forcing artificial registration. The alternative — registering a fake owner to make the output look nicer — would have made the diagnostic lie about real ownership, violating the truth-in-reporting invariant of the triage path. The verification suite validates reality, not cosmetics.

### 4.4 VMM Intermediate Page-Table Reclamation (Inherited Debt DEBT-02)

* **Problem.** `vmm_unmap_page()` does not reclaim emptied intermediate page tables. Stack create/destroy cycles could, in an unbounded window, accumulate orphaned PT frames.
* **Mitigation.** Quantified the exposure before accepting it: all 64 slots live inside one 4 MiB span, so the intermediate paging overhead is structurally bounded to at most 2 PT frames (8 KiB), permanently reused across every allocation cycle. This converted a potential leak into a fixed, negligible constant. Recursive PT reclamation remains formally deferred as documented debt — implementing it now would risk corrupting active mappings in adjacent windows for zero measurable gain.

### 4.5 Early `build.py` Invocation Errors

* **Problem.** During chunk-staging builds, the build targets were invoked positionally (`python tools/build.py clean`), which `argparse` rejected — targets require the `--target` flag. This was a workflow friction point, not a code issue, but it cost one cycle.
* **Mitigation.** Corrected all invocations to `python tools/build.py --target <name>`; no build script changes needed.

---

## 5. Verification Evidence

Five of five automated targets pass on the final tree:

| Suite | Result | Artifact |
| --- | --- | --- |
| `boot-verify` (BIOS) | PASSED | `verify_boot_verify.txt` |
| `uefi-verify` (OVMF) | PASSED | `verify_uefi_verify.txt` |
| `exception-verify` (generic `#PF` regression) | PASSED | `verify_exception_verify.txt` |
| `stack-guard-verify` (new) | PASSED | `verify_stack_guard_verify.txt` |
| `all` (clean build + all suites) | PASSED | `verify_all.txt` |

Controlled guard-violation capture (serial, final):

```text
[TEST] Deliberately triggering controlled Stack Guard Page Fault (#PF) at 0xFFFFB00000000FF8...
[EXCEPTION] Page Fault (#PF)
[EXCEPTION] Vector: 14
[EXCEPTION] Fault Address (CR2): 0xFFFFB00000000FF8
[EXCEPTION] Error Code: 0x0000000000000002
[FAULT] TYPE=KERNEL_STACK_GUARD
[FAULT] ADDRESS=0xFFFFB00000000FF8
[STACK] THREAD_ID=0
[STACK] SLOT=0
[STACK] GUARD_VIOLATION=CONFIRMED
[EXCEPTION] Cause: Non-present page
[EXCEPTION] Access: Write
[EXCEPTION] Privilege: Supervisor
[PANIC] Critical early kernel failure detected
[STATUS] System halted safely (failure state)

```

Commit structure (capability-wise, per review policy):

| Commit | Scope |
| --- | --- |
| `6275aa3` | Architecture docs, investigation report, ADR-0005 |
| `9ee1258` | WP-04 — PMM-backed stack allocator + guard page invariant |
| `9d264f2` | WP-05 — Registry ownership + guard isolation self-tests |
| `7465ea4` | WP-06 — Allocation-free `#PF` guard triage |
| `2a91944` | WP-07 — Controlled verification probe + `stack-guard-verify` target |

---

## 6. Forward Notes for MS-04

* **LIMIT-07:** 64 concurrent dynamic stacks is a static ceiling; 65th allocation fails cleanly via rollback. Scale the window (multi-PDPT) when the scheduler lands.
* **LIMIT-08:** Guarding is lower-boundary only (stacks grow down). Upper-boundary faults hit the unmapped cushion and report as generic non-present faults — revisited with user-space stacks in MS-05.
* **LIMIT-09:** A kernel stack overflow is, by design, a panic halt. Per-thread fault recovery is a policy decision deferred until the scheduler can actually own a faulting thread.

**Recommendation:** Merge `feature/ms-03.4-stack-guard-pages`, tag `v-M-03.4`. The execution foundation is now safe to build a preemptive scheduler on top of.