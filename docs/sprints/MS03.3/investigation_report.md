```markdown
# MS-03.3 Investigation Report — WP-00: Baseline Audit & Dependency Map

**Milestone:** MS-03.3 — Task & Thread Foundation  
**Work Package:** WP-00 — Repository Audit and Baseline Verification  
**Status:** COMPLETE  
**Date:** `2026-12-17`  
**Branch:** `feature/ms-03.3-task-thread-foundation`  
**Audited commit:** `4a0d128c313044230d4300738407abc998812b56` (merge of PR #9 on `main`)  
**Baseline equivalence:** HEAD tree is content-identical to tag `v-M-03.2` (`TAG4a0d128c313044230d4300738407abc998812b56`)  
**Baseline verification:** 4/4 targets PASS (`all`, `boot-verify`, `uefi-verify`, `exception-verify`)

---

## 1. Executive Summary

WP-00 audited the MS-03.2 baseline before any MS-03.3 source work. The audited HEAD (merge commit of PR #9) is tree-identical to the `v-M-03.2` tag; the tag sits on the pre-merge commit and the merge introduced zero content delta. The full existing verification suite (BIOS, UEFI/OVMF, controlled page fault) passes on the development machine and in CI configuration.

The audit produced a complete picture of the contracts MS-03.3 must build on:

- The **kernel heap** (ADR-0004) provides `kmalloc_aligned` / `kfree` with power-of-two alignment `>= 16`, deterministic failure (`nullptr` / `false`), and built-in double-free rejection. This is the allocation provider for kernel execution stacks — no new allocator is required.
- The **exception frame ABI** (176 bytes, 9 `static_assert`-pinned offsets) and interrupt entry/return assembly are stable, tripwired contracts that MS-03.3 must not modify or silently reuse as a thread context.
- The **TSS** currently points RSP0 at the boot stack and IST1 at a statically reserved 16 KiB double-fault stack; both remain untouched in MS-03.3.
- The **test convention** is in-kernel self-tests validated by serial markers enumerated in `tools/build.py` (`REQUIRED_BOOT_MARKERS`, L606). MS-03.3 tests will be additive marker entries on the same mechanism.
- Guard pages for heap-allocated kernel stacks are **not safely implementable within existing contracts** (evidence in Section 8, finding F-03) and are deferred behind an ADR-gated architectural change, as anticipated by the sprint brief.

No source files were modified during WP-00. The only repository mutations are documentation and evidence logs under `docs/sprints/MS03.3/`.

---

## 2. Repository & Baseline State (AC-01)

| Item | Result |
| :--- | :--- |
| Remote | `https://github.com/raghavendrashivam474/aryntra-os.git` |
| Baseline branch | `main` @ `4a0d128c313044230d4300738407abc998812b56` (merge PR #9 `feature/ms-03.2-kernel-heap`) |
| Tag `v-M-03.2` | `TAG4a0d128c313044230d4300738407abc998812b56` (pre-merge commit) |
| Tag vs HEAD tree | **Identical** (`git diff v-M-03.2 HEAD` empty) |
| Working tree at audit | Clean (no uncommitted tracked changes) |
| Sprint branch | `feature/ms-03.3-task-thread-foundation` (created from HEAD) |
| Milestone tag history | `v-M-00` through `v-M-03.2` present |

**Baseline decision:** MS-03.3 branches from HEAD (the integrated main-line merge), not from the tag, because the merge commit is the reviewed, CI-passing integration point and is content-identical to the tag.

### 2.1 Baseline verification run (Block 6 evidence)

| Target | Result | Duration | Evidence log |
| :--- | :--- | :--- | :--- |
| `all` | PASS (exit 0) | 41 s | `verify_block6_all.txt` |
| `boot-verify` | PASS (exit 0) | 16 s | `verify_block6_boot_verify.txt` |
| `uefi-verify` | PASS (exit 0) | 8 s | `verify_block6_uefi_verify.txt` |
| `exception-verify` | PASS (exit 0) | 7 s | `verify_block6_exception_verify.txt` |

All 31 `REQUIRED_BOOT_MARKERS` detected in both BIOS and UEFI runs; the controlled page-fault regression matched all 12 required fault-triage markers (CR2 `0xFFFFDEADBEEF0000`, non-present, write, supervisor, deterministic halt).

---

## 3. Development Environment

| Tool | Version | Note |
| :--- | :--- | :--- |
| QEMU | `11.1.0 (v11.1.0-12130-ge470268ff4)` | Docs reference 9.x for MS-03.2; 11.1.0 produces identical marker results — recorded as environment delta, not a regression |
| Clang/LLD | `22.1.8` (`llvm-project` `ca7933e47d3a3451d81e72ac174dcb5aa28b59d1`) | MS-03.2 documented Clang 19; newer toolchain passes all verifications |
| NASM | `2.16.01 compiled on May 3 2024` | |
| Python | `3.13.14` | Drives `tools/build.py` |

Windows + PowerShell 5.1 as specified in the brief.

---

## 4. Memory Subsystem Audit

### 4.1 Kernel Heap — MS-03.3 allocation provider

Contract (`kernel/include/memory/kernel_heap.hpp`, ADR-0004):

- `void* KernelHeap::allocate(size_t size, size_t alignment = 16)`
- `bool KernelHeap::deallocate(void* ptr)` — returns `false` on invalid/double free
- C wrappers: `kmalloc(size)`, `kmalloc_aligned(size, alignment)`, `kfree(ptr)`
- Alignment: power-of-two only, minimum 16 (non-power-of-two is rejected with `nullptr`)
- Failure: deterministic `nullptr` / `false` returns; no panics
- Region model: 2 MiB minimum regions at `0xFFFFA00000000000`, 1 GiB ceiling
- Block model: 32-byte boundary-tag headers, 16-byte aligned, first-fit free list
- Self-tests: `run_backing_self_test()`, `run_allocator_self_test()` — both run at boot and are included in the marker contract

**Implication:** A 16 KiB kernel stack allocated via `kmalloc_aligned(16384, 4096)` is a first-fit block inside an existing region — no region churn, no PMM/VMM interaction beyond the region's initial mapping. Repeated create/destroy cycles reuse freed blocks.

### 4.2 Physical Memory Manager

- `allocate_frame(uint64_t&)` / `release_frame(uint64_t)` — frame-granular
- `phys_to_virt` / `virt_to_phys` via HHDM offset
- Default-deny bitmap initialization; kernel image/stack and non-usable regions protected
- MS-03.3 does not call the PMM directly; it goes through the heap

### 4.3 Virtual Memory Manager

- `map_page(vaddr, paddr, flags)` / `unmap_page(vaddr)` / `translate(vaddr, &paddr)`
- `PageFlags` namespace defines `PRESENT`, `WRITABLE`, `USER`, `NO_EXECUTE` (bit 63), etc.
- Attaches to the Limine-provided CR3; `invlpg` on unmap

### 4.4 Constraints on the MS-03.3 stack manager

1. Use `kmalloc_aligned` / `kfree` exclusively. Do not modify the heap.
2. Heap blocks live inside heap regions whose pages the heap assumes are mapped; interior pages must not be unmapped or re-flagged (see F-03).
3. Heap is single-core, non-reentrant, and ISRs are zero-allocation (LIMIT-02). All task/thread lifecycle calls are thread-context only.
4. No global `operator new`/`delete` exists (LIMIT-04) — MS-03.3 uses the explicit C API / `KernelHeap` methods, consistent with the codebase.

---

## 5. CPU Descriptor & Interrupt Audit

### 5.1 Exception frame ABI (frozen contract)

`kernel/include/arch/x86_64/exception_frame.hpp` — `[[gnu::packed]]`, 176 bytes:

| Offset | Field(s) |
| :--- | :--- |
| `0–111` | `r15..rax` (15 GPRs; pushed `rax` → `r15`, so `r15` at TOS) |
| `112–119` | `rax` (asserted at 112) |
| `120–127` | `vector` (normalized by stub) |
| `128–135` | `error_code` (dummy 0 pushed when CPU pushes none) |
| `136–175` | hardware frame: `rip`, `cs`, `rflags`, `rsp`, `ss` |

Nine `static_assert`s pin every offset. **MS-03.3 must not modify this file.** The asserts act as an automatic regression tripwire (AC-05).

### 5.2 Interrupt entry/return paths

- `isr_common_stub` (exceptions 0–31): push 15 GPRs, `cld`, `rdi = frame`, call `exception_dispatcher` — **terminal** (`[[noreturn]]` → `panic`).
- `irq_common_stub` (vectors 32–255): same push order, call `irq_dispatcher`, pop registers, `add rsp, 16`, `iretq`.
- Spurious vector `0xFF`: counted, **no EOI** (Intel SDM compliance).
- Dispatch path performs **no heap allocation** — zero-allocation ISR invariant confirmed in code (AC-16 baseline).

### 5.3 GDT / TSS

- Selectors: kernel code `0x08`, kernel data `0x10`, TSS `0x18`; 5-entry GDT.
- TSS: 104 bytes, `rsp0 = &kernel_boot_stack_top`, `ist[0]` (IST1) = statically reserved `alignas(16) uint8_t g_double_fault_stack[16384]`, stack top = `base + size` (downward growth precedent).
- Boot stack evidence from `boot/entry.asm`:

```nasm
; 16-byte-aligned stack, and jumps into C++ boot handoff.
global kernel_boot_stack_bottom
global kernel_boot_stack_top
kernel_boot_stack_bottom:
    resb 65536 ; 64 KiB deterministic early kernel stack
kernel_boot_stack_top:

```

* **MS-03.3 does not touch the TSS** — no context switching, RSP0/IST rewiring is out of scope.

### 5.4 Kernel initialization order (from `kernel/main.cpp`)

1. COM1 serial init
2. BootInfo validation (stack top alignment, HHDM, memory map)
3. Rust runtime ABI check
4. PMM init + self-test
5. VMM init + self-test
6. `KernelHeap` init + backing/allocator self-tests + live alloc/free demo
7. `initialize_descriptors()`: GDT init → TSS init → GDT load → TSS load → IDT (0–31 exceptions, IST1 on #DF; 32–255 IRQs) → IDT load
8. LAPIC init → I/O APIC init → LAPIC timer init → `sti` → observe 5 ticks
9. Optional controlled #PF (`ARYNTRA_TEST_PAGE_FAULT`)
10. Final status lines → `halt_safe()`

**Insertion points for MS-03.3** (see Section 9): execution-manager initialization after step 6; execution self-test demonstration after step 8.

---

## 6. Build & Verification System

### 6.1 `tools/build.py` (978 lines)

Targets: `all`, `asm`, `cpp`, `rust`, `link`, `kernel`, `image`, `verify`, `boot-verify`, `uefi-verify`, `exception-verify`, `run`, `run-uefi`, `debug`, `clean`.

Relevant functions:

* `build_kernel_objects` (accepts `extra_defines` — used by the controlled-PF test)
* `run_boot_verification` (15 s timeout)
* `run_uefi_verification` (120 s, OVMF discovery)
* `run_exception_verification` (5 s)
* `verify_artifacts`

### 6.2 Serial marker contract

* `REQUIRED_BOOT_MARKERS` at L606 — 31 exact-match strings checked against QEMU serial output for **both** BIOS and UEFI verification. Missing marker → non-zero exit.
* Separate `required_pf_markers` list (L853, 12 markers) for the controlled page-fault regression.
* **MS-03.3 impact:** New self-test output lines must be added *additively* to `REQUIRED_BOOT_MARKERS`. Exact marker strings will be defined in WP-01/WP-06 (proposed prefixes: `[EXECMGR]`, `[TASK]`, `[THREAD]`). This is an additive edit explicitly permitted by the brief (§9.5); no existing marker may change.

### 6.3 CI (`.github/workflows/`)

* `build-checks.yml` — Ubuntu: clang/lld/nasm/qemu/ovmf + Rust stable, runs `python3 tools/build.py --target all` on pushes to `main`, `feat/**`, `fix/**`, `docs/**` and on PRs to `main`. The feature branch name `feature/ms-03.3-task-thread-foundation` **does not match `feat/**`** — CI runs when the PR to `main` is opened (acceptable; note for the reviewer).
* `repository-checks.yml` — directory-structure and governance checks (`fetch-depth: 0`, required dirs list).

---

## 7. Inherited Limitations (MS-03.2 register — confirmed still applicable)

| ID | Summary | MS-03.3 relevance |
| --- | --- | --- |
| LIMIT-01 | Heap virtual address monotonic advance on region release | Benign: thread create/destroy cycles reuse blocks; regions are not released |
| LIMIT-02 | Heap single-core, non-reentrant; zero-allocation ISR rule | Hard contract: no task/thread API calls from ISR context |
| LIMIT-03 | `NO_EXECUTE` deferred; EFER.NXE unvalidated | Blocks NX-based stack protection in this milestone |
| LIMIT-04 | No global `new`/`delete` | MS-03.3 uses `kmalloc`-family APIs explicitly |
| DEBT-01 | PMM bitmap sizing from `highest_address` | None — MS-03.3 does not touch PMM |
| DEBT-02 | VMM intermediate page-table reclamation absent | Compounds F-03 (guard-page deferral) |
| DEBT-03 | `map_page` partial-failure rollback incomplete | Relevant only if guard pages were attempted — deferred |

Also inherited: no scheduler, no context switching, single core, no user address spaces, no process isolation — all remain true and are restated in the MS-03.3 known-limitations register at closure.

---

## 8. Findings → MS-03.3 Design Constraints (input to WP-01)

| ID | Finding | Design consequence |
| --- | --- | --- |
| F-01 | Heap API: `kmalloc_aligned`/`kfree`, pow2 alignment ≥ 16, deterministic failure, double-free rejected | Stack manager is a thin, explicit owner over these calls; failure rollback is expressible |
| F-02 | DF-stack precedent: `alignas(16)`, top = `base + size`, downward growth | Kernel stack top = `base + size`; page-aligned base via `alignment = 4096`; size multiple of 16 ⇒ 16-byte aligned top |
| F-03 | Guard pages unsafe now: (a) unmapping interior heap-region pages breaks heap region assumptions; (b) DEBT-02; (c) LIMIT-03 NX unvalidated | **Defer guard pages.** Requires VMM-mapped dedicated stack regions + EFER.NXE validation → ADR-gated future change |
| F-04 | `ExceptionFrame` ABI frozen by 9 `static_assert`s | `ThreadContext` is a **separate** structure mirroring the register set; conversion path documented, not implemented; `exception_frame.hpp` untouched |
| F-05 | TSS RSP0/IST1 wired to static boot/DF stacks; no context switch exists | TSS/GDT untouched in MS-03.3; no `Running`-state stack juggling |
| F-06 | Zero-allocation ISR invariant, spurious-IRQ handling, EOI discipline | All lifecycle/registry APIs are thread-context-only; documented as hard rule (AC-16) |
| F-07 | Init order (§5.4) | Execution-manager init after heap self-tests; self-test demo after timer verification (proves coexistence with live interrupts) |
| F-08 | Marker-driven verification; `all` = CI entry point | MS-03.3 self-test emits new markers, added additively to `REQUIRED_BOOT_MARKERS` |
| F-09 | Heap + kernel are single-core | Registry/manager are single-core by design; no locks, no lock-free structures (per brief §6) |
| F-10 | No existing ID scheme anywhere in kernel | Monotonic `uint64_t` task/thread IDs, never reused; exhaustion (2^64) documented as non-goal |
| F-11 | Bounded, deterministic behavior preferred (markers, fixed tables e.g. 256-entry IDT) | Registry uses a fixed-capacity table with documented capacity constant; duplicate-ID registration rejected |
| F-12 | QEMU/Clang version deltas vs MS-03.2 docs | Recorded; marker-identical results; no action |
| F-13 | `tests/` is a placeholder; self-tests live in-kernel | MS-03.3 follows the in-kernel `run_self_test()` convention; no host-side test harness |

**Default stack size (investigation input, final decision in WP-01):** The codebase precedent is 16 KiB (double-fault stack; boot stack per §5.3 evidence). Proposal: configurable constant, default 16 KiB, justified by (a) in-repo precedent, (b) C++ frame depth expectations, and (c) heap block granularity. WP-01 ratifies or adjusts with test evidence.

---

## 9. Dependency & Insertion Map

```text
kernel_main
  1  serial init
  2  BootInfo validation
  3  Rust ABI check
  4  PMM init + selftest
  5  VMM init + selftest ------------------\
  6  KernelHeap init + selftests -----------|--> [EXECMGR] init        <-- MS-03.3 INSERTION A
  7  descriptors (GDT/TSS/IDT)              |      (depends: heap ready; before sti)
  8  LAPIC/IOAPIC/timer, sti, tick check    |
  9  [EXECMGR] self-test demo  <---------------- MS-03.3 INSERTION B
     (depends: heap + live interrupts; proves ISR coexistence)
 10  final status markers (incl. new [EXECMGR] operational marker)
 11  halt_safe()

```

MS-03.3 depends on: `KernelHeap` (allocation), serial (test output), existing init-order discipline.

MS-03.3 must **NOT** depend on: descriptors/APIC state (except that the demo runs after they are live), PMM/VMM direct calls, TSS.

---

## 10. Risk Register

| ID | Risk | Mitigation |
| --- | --- | --- |
| R-01 | Thread create/destroy cycles leaking heap blocks (rollback bugs) | Transactional creation (WP-04), repeated-cycle stress test (WP-06), heap statistics before/after comparison |
| R-02 | Stack-size choice too small for future exception nesting on thread stacks | Threads never run in MS-03.3; size is metadata-only; revisit at context-switch milestone with measurement |
| R-03 | Marker list edit breaks existing verification | Additive-only edit; run full 4-target regression before PR |
| R-04 | Branch name not covered by CI push filter (`feat/**`) | CI validates on PR to `main`; acceptable per governance; noted for reviewer |
| R-05 | Registry fixed capacity rejected by future multi-thread scaling | Capacity is a documented constant; registry internals hidden behind API to allow later replacement |

---

## 11. Evidence Index

| File | Content |
| --- | --- |
| `audit_raw_block3.txt` | Memory subsystem headers + heap implementation head (transcript) |
| `audit_raw_block4.txt` | CPU/interrupt audit incl. exception frame, stubs, `main.cpp` (transcript) |
| `audit_raw_block5.txt` | Gap-fill: `cpu.hpp`, TSS, IDT, `boot_info`, `build.py` CLI, MS-03.2 limitations (transcript) |
| `verify_block6_all.txt` | Full `--target all` output |
| `verify_block6_boot_verify.txt` | BIOS verification output |
| `verify_block6_uefi_verify.txt` | UEFI verification output |
| `verify_block6_exception_verify.txt` | Controlled page-fault output |

---

## 12. Conclusion — WP-00 Gate

Baseline verified (AC-01), architecture contracts mapped, design constraints derived, and risks registered. No source files were modified. WP-00 is complete; work proceeds to WP-01 (task/thread model and state-transition specification) for design review before any kernel implementation.