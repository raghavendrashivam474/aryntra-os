# Engineering Report: MS-03.1 — Interrupt & Timer Infrastructure

**Target Architecture:** `x86_64` (Freestanding C++20 / NASM ELF64)  
**Branch:** `feat/ms03-1-interrupt-timer-infra` (Base: `v-M-02.4` / `1159bd4`)  
**Status:** Implemented & Verified (SeaBIOS, UEFI/OVMF, and `#PF` Exception Regression Suite Passing)

---

## 1. Executive Summary

Milestone **MS-03.1** transitions Aryntra OS from a strictly synchronous, single-threaded execution model (capable only of catching fatal CPU exceptions 0–31) to an asynchronous, hardware-interrupt-driven kernel. 

In this milestone, we neutralized the legacy 8259 PIC, discovered and mapped the x86-64 Local APIC (LAPIC) and I/O APIC via explicitly uncacheable (`PCD`) virtual memory pages, expanded the Interrupt Descriptor Table (IDT) from 32 exception gates to all 256 architectural vectors with returning ISR assembly stubs (`iretq`), implemented a deterministic C++ IRQ dispatch table with hardware End-of-Interrupt (EOI) lifecycle management, and brought up the Local APIC periodic hardware timer on vector `0x30` (48).

*Note on Milestone Taxonomy:* During planning after `MS-02.4`, this work was transiently referred to as `MS-02.5` in forward-looking notes. Because asynchronous interrupt delivery and hardware timers represent the foundational boundary for Phase 03 (Execution & Scheduling) rather than Phase 02 (Memory & Static Descriptors), this milestone was formally designated **MS-03.1** (tracked in `ADR-0003`) without mutating historical `MS-00`–`MS-02.4` records.

---

## 2. What Was Implemented (Subsystem Breakdown)

| Layer / File | Responsibility |
| :--- | :--- |
| **`kernel/include/arch/x86_64/cpu.hpp`** | Low-level privileged CPU intrinsics: `cpuid`, `rdmsr`, `wrmsr`, Legacy Port I/O (`inb`/`outb`, `inw`/`outw`, `inl`/`outl`, `io_wait`), interrupt state control (`cli`, `sti`, `read_rflags`, `are_interrupts_enabled`), and execution hints (`hlt`, `pause`). |
| **`kernel/include/arch/x86_64/apic/apic_registers.hpp`** | Architectural constants for `IA32_APIC_BASE` MSR (`0x1B`), Local APIC MMIO register offsets (`0x020` ID through `0x3E0` Timer Divide), LVT bitmasks, I/O APIC indirect register offsets (`IOREGSEL`/`IOWIN`), and canonical virtual MMIO addresses (`0xFFFFFF7000000000` and `0xFFFFFF7000001000`). |
| **`kernel/arch/x86_64/apic/local_apic.cpp` (`.hpp`)** | CPUID leaf 1 EDX bit 9 detection, `IA32_APIC_BASE` physical base extraction and hardware enable, VMM uncacheable page mapping, legacy 8259 PIC masking (`0xFF` to ports `0x21`/`0xA1`), LVT initialization, Spurious Interrupt Vector Register (`SVR`) activation on vector `0xFF`, and `send_eoi()`. |
| **`kernel/arch/x86_64/apic/io_apic.cpp` (`.hpp`)** | Indirect MMIO access (`IOREGSEL` @ `0x00`, `IOWIN` @ `0x10`), Redirection Table discovery (24 pins on QEMU/ICH9), initial masking of all external pins, and `route_isa_irq()` for mapping external pins to vectors `0x20`–`0x2F`. |
| **`kernel/arch/x86_64/interrupt_stubs.asm`** | Dual-path assembly entry layer. Preserved `isr_stub_0`..`31` -> `isr_common_stub` (`[[noreturn]]` exception path) and added NASM macro-generated `irq_stub_32`..`255` -> `irq_common_stub` (full GPR state save, System V ABI alignment, call to `irq_dispatcher`, GPR restoration, stack cleanup, and `iretq`). |
| **`kernel/arch/x86_64/interrupts.cpp` (`.hpp`)** | Populated IDT vectors `0–31` with `isr_stub_table` and `32–255` with `irq_stub_table`. Implemented `register_irq_handler()` and `extern "C" void irq_dispatcher(ExceptionFrame*)`. |
| **`kernel/arch/x86_64/timer/lapic_timer.cpp` (`.hpp`)** | Local APIC periodic timer driver (`LVT_TIMER` = `0x30 | PERIODIC`, Divider = `16`), non-blocking ISR incrementing an atomic tick counter, and `get_ticks()`. |
| **`kernel/main.cpp` & `tools/build.py`** | Deterministic bring-up sequence in `kernel_main`, interrupt-driven wait loop (`hlt` + `get_ticks()`) verifying monotonic tick progression before either halting safely or executing the `#PF` regression test, and automated QEMU BIOS/UEFI serial log assertions. |

---

## 3. How It Was Implemented (Low-Level Mechanics)

### 3.1. Vector Allocation Contract (`ADR-0003`)
To prevent overlapping legacy PIC vectors with Intel-reserved CPU exception vectors (`0x00`–`0x1F`), the 256-entry IDT was partitioned as follows:
* **`0x00` – `0x1F` (0–31):** Architectural CPU Exceptions. Routed to `exception_dispatcher()`. Terminal panic; `#DF` (Vector 8) uses `IST1`.
* **`0x20` – `0x2F` (32–47):** External Hardware IRQs (I/O APIC pins 0–15). Masked by default until individual device drivers register handlers.
* **`0x30` (48):** Local APIC Periodic Timer interrupt.
* **`0x31` – `0xFE` (49–254):** Reserved for MSI/MSI-X and IPIs.
* **`0xFF` (255):** Local APIC Spurious Interrupt Vector.

### 3.2. Uncacheable MMIO Mapping via VMM
Neither the Local APIC (`0xFEE00000`) nor the I/O APIC (`0xFEC00000`) sits in standard usable RAM, and Limine's Higher-Half Direct Map (HHDM) is only guaranteed to cover physical memory ranges reported as usable/bootloader-reclaimable—or if it maps lower 4 GiB, it maps it with Write-Back (`WB`) caching.
* Reading or writing APIC registers through a Write-Back cached mapping causes fatal state desynchronization (e.g., EOI writes sitting in L1/L2 cache instead of hitting the APIC register file).
* **Implementation:** We reserved a dedicated higher-half kernel MMIO window (`0xFFFFFF7000000000` for LAPIC, `0xFFFFFF7000001000` for I/O APIC) and mapped the 4 KiB physical pages via `vmm::map_page()` using `PageFlags::PRESENT | PageFlags::WRITABLE | PageFlags::NO_CACHE` (`PTE_PCD = 1 << 4`), followed by an immediate `invlpg` inside `vmm::map_page()`. All 32-bit register accesses use `volatile uint32_t*` loads/stores.

### 3.3. Dual-Path Assembly Stubs & Unified `ExceptionFrame` ABI
Rather than inventing a second stack frame structure for IRQs, we reused the 176-byte `ExceptionFrame` (`static_assert(sizeof(ExceptionFrame) == 176)`) established in MS-02.4:
1. When an interrupt in range `32–255` fires, the CPU pushes `SS`, `RSP`, `RFLAGS`, `CS`, and `RIP` (40 bytes).
2. Because hardware IRQs never push a hardware error code, `IRQ_STUB` pushes a dummy `0` (`push qword 0`) followed by the vector number (`push qword %1`), bringing the stack to 56 bytes.
3. `irq_common_stub` pushes all 15 general-purpose registers (`RAX` through `R15`, 120 bytes). Total frame size: `56 + 120 = 176 bytes` (`176 % 16 == 0`).
4. Before `call irq_dispatcher`, `RSP` is 16-byte aligned. The `call` instruction pushes the 8-byte return address, satisfying the System V AMD64 ABI requirement (`(RSP + 8) % 16 == 0` upon function entry).
5. On return from `irq_dispatcher`, `irq_common_stub` pops `R15`–`RAX`, executes `add rsp, 16` to strip the vector number and dummy error code, and executes `iretq`, which atomically restores `RIP`, `CS`, `RFLAGS` (re-enabling `IF`), `RSP`, and `SS`.

### 3.4. Interrupt Gate Semantics & EOI Ordering
All 256 IDT entries are configured as 64-bit **Interrupt Gates** (`Type = 0x8E`, `DPL = 0`), not Trap Gates (`0x8F`).
* **Why:** An Interrupt Gate instructs the CPU to automatically clear `RFLAGS.IF` upon entering the ISR before executing the first instruction of the stub. This prevents re-entrant timer interrupts from overflowing the kernel stack while an ISR is actively running.
* **EOI Lifecycle:** Inside `irq_dispatcher(ExceptionFrame* frame)`:
  1. If `frame->vector == 0xFF` (Spurious Interrupt), the dispatcher increments the spurious counter and returns **without** writing to the LAPIC EOI register, strictly adhering to Intel SDM Vol. 3A §10.9.
  2. For vectors `32–254`, the registered handler (if any) is invoked first, and `apic::LocalApic::send_eoi()` (writing `0x0` to offset `0x0B0`) is issued before returning to `irq_common_stub`.

---

## 4. Problems Encountered & How We Mitigated Them

During implementation and verification, we encountered both architectural hazards and concrete build/runtime issues:

### Problem 1: Build Verification Regression on IDT Log Marker
* **What Happened:** When updating `kernel/arch/x86_64/interrupts.cpp` to install both exception stubs (`0–31`) and hardware IRQ stubs (`32–255`), we updated the serial log message from:
  `[IDT] 256 descriptor gates populated`
  to:
  `[IDT] 256 descriptor gates populated (0-31 exceptions, 32-255 IRQs)`
* **Symptom:** `python tools/build.py --target test` failed its automated log assertion check despite the kernel booting and ticking cleanly.
* **Root Cause:** `tools/build.py` checks `REQUIRED_LOG_MARKERS` using exact line equality (`any(line.strip() == marker for line in captured_lines)`), not substring matching.
* **Mitigation:** Reverted the log line in `interrupts.cpp` back to the exact canonical string `[IDT] 256 descriptor gates populated` to preserve 100% backward compatibility with the MS-02.4 test contract, and added the new MS-03.1 markers (`[INTERRUPTS] ...`, `[TIMER] ...`) sequentially.

### Problem 2: Unqualified Namespace Lookup in `kernel/main.cpp`
* **What Happened:** During compilation of `kernel/main.cpp`, Clang failed with:
  `error: use of undeclared identifier 'arch'; did you mean 'aryntra::arch'?` at line 58.
* **Root Cause:** In `kernel/main.cpp`, the helper function `get_cpu_vendor()` sits in an anonymous namespace *outside* `namespace aryntra`. When refactoring `get_cpu_vendor()` to use our new centralized `cpu::cpuid()` intrinsic instead of raw inline assembly, calling `arch::x86_64::cpu::cpuid(...)` failed because `using namespace aryntra;` was scoped locally inside `kernel_main()`, not at file scope.
* **Mitigation:** Explicitly fully-qualified the call as `aryntra::arch::x86_64::cpu::cpuid(0, ebx, ecx, edx)` inside the anonymous namespace.

### Problem 3: ISR Deadlock / Serial I/O Re-entrancy Hazard
* **What Happened (Architectural Hazard):** In early kernel bring-up, it is tempting to print `[TIMER] Tick count: N` directly inside `LapicTimer::handle_interrupt()` over COM1 UART (`0x3F8`).
* **Root Cause:** Polling UART Line Status Register (`0x3FD` THRE bit) inside an ISR takes hundreds of thousands of CPU cycles at 115200 baud. Furthermore, if the main thread is mid-way through ` serial::log_line()` when a timer IRQ fires and also calls `serial::log_line()`, output interleaves or corrupts UART state.
* **Mitigation:** Enforced a strict **zero-I/O, lock-free ISR rule**. `LapicTimer::handle_interrupt()` performs a single atomic relaxed increment (`__atomic_add_fetch(&m_ticks, 1, __ATOMIC_RELAXED)`). All UART serial logging is performed exclusively by the foreground thread in `kernel_main()`, which sleeps via `cpu::hlt()`, wakes on each interrupt, reads `LapicTimer::get_ticks()`, and logs the observed tick progression safely.

### Problem 4: Legacy 8259 PIC Spurious Interference
* **What Happened (Architectural Hazard):** Even when using the Local APIC and I/O APIC, QEMU/PC platforms power on with the legacy dual 8259 PIC active and mapped to vectors `0x08–0x0F` and `0x70–0x77`. Once `sti` is executed, a stray legacy PIT or keyboard edge on the 8259 PIC can fire vector `0x08`, which the CPU misinterprets as a `#DF` (Double Fault) exception.
* **Mitigation:** Before enabling the Local APIC or executing `sti`, `LocalApic::disable_legacy_pic()` writes `0xFF` to both `PIC1_DATA` (`0x21`) and `PIC2_DATA` (`0xA1`) with I/O delay barriers (`outb(0x80, 0)`), and `IoApic::init()` explicitly sets bit 16 (`IOAPIC_INT_MASKED`) across all 24 I/O APIC redirection entries before `sti` is ever executed.

---

## 5. Verification & Empirical Proof

The implementation was validated across three automated QEMU execution targets via `python tools/build.py --target all`:

1. **Legacy BIOS Boot (SeaBIOS):**
   * Local APIC detected at `0xFEE00000` (ID `0`, Version `0x14`).
   * I/O APIC discovered at `0xFEC00000` (ID `0`, 24 Redirection Entries masked).
   * LAPIC Timer registered on Vector `0x30`, `sti` executed, and ticks `1`, `2`, `3`, `4` deterministically observed via `hlt` wakeups.
2. **UEFI Boot (OVMF / EDK2):**
   * Verified identical APIC discovery, VMM MMIO mapping (`NO_CACHE`), and periodic timer delivery under UEFI firmware handoff (34 memory map entries, 248 MiB usable RAM).
3. **Controlled `#PF` Exception Regression Suite (`ARYNTRA_TEST_PAGE_FAULT`):**
   * Verified that after hardware interrupts (`sti`) and the periodic timer are active, triggering a supervisor write fault at `0xFFFFDEADBEEF0000` still cleanly vectors through IDT entry 14 (`isr_stub_14`), captures `CR2` and `RFLAGS = 0x10286` (confirming `IF=1` was active in the interrupted context prior to exception entry), and halts deterministically.

---

## 6. Final Git Commit Action (When Ready)

Whenever you are ready to lock in the branch state on `feat/ms03-1-interrupt-timer-infra`, run:

```powershell
git add -A
git commit -m "feat(arch/x86_64): implement MS-03.1 APIC interrupt & timer infrastructure"
```