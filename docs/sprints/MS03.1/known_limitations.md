# Aryntra OS — MS-03.1 Known Limitations

**Milestone:** MS-03.1 — Interrupt & Timer Infrastructure  
**Status:** Documented  

---

## 1. Architectural Scope Boundaries

The following capabilities were explicitly excluded from MS-03.1 in accordance with the milestone engineering brief and remain scheduled for future milestones:

* **Task Preemption & Context Switching:**
  * The kernel responds asynchronously to hardware timer interrupts and increments a monotonic tick counter, but does not perform thread or process preemption.
  * Execution returns to the interrupted synchronous baseline via `iretq`.
  * **Scheduled for:** MS-03.2 / MS-04.1 (Scheduler & Thread Infrastructure).
* **Multiprocessor (SMP) & Secondary APIC Initialization:**
  * Only the Bootstrap Processor (BSP) Local APIC is discovered and enabled.
  * Application Processors (APs) remain in reset/halt state.
  * Inter-Processor Interrupts (IPIs) are unconfigured.
* **Dynamic ACPI Table Parsing (`MADT` / `DMAR`):**
  * The Local APIC physical base is discovered from `IA32_APIC_BASE` MSR (`0x1B`).
  * The primary I/O APIC is configured at standard physical base `0xFEC00000`.
  * Full ACPI `RSDP` / `RSDT` / `XSDT` / `MADT` parsing for non-standard multi-IOAPIC platforms is deferred to the ACPI driver sprint.
* **Dynamic Timer Frequency Calibration:**
  * The Local APIC Timer is configured with a deterministic countdown value for periodic tick delivery in QEMU.
  * Wall-clock calibration against PIT / HPET / TSC is scheduled for future timekeeping milestones.
* **User Mode (Ring 3) Interrupt Gates:**
  * All IDT gates remain configured with `DPL=0` (Kernel Mode only).