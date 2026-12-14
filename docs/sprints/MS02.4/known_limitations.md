# Aryntra OS — MS-02.4 Known Limitations
**Milestone:** MS-02.4 — CPU Descriptors & Exception Handling  
**Status:** Documented  

---

## 1. Architectural Scope Boundaries
The following capabilities were explicitly excluded from MS-02.4 in accordance with the milestone engineering brief and remain scheduled for future milestones:

1. **Hardware Interrupt Controller (PIC / APIC / IOAPIC):**
   - The legacy 8259 PIC is not remapped or disabled; local APIC is not enabled.
   - External hardware interrupts (IRQs) remain masked (`cli`).
   - Scheduled for: **MS-02.5 (Interrupt Subsystem & Timer Architecture)**.

2. **Preemption & Hardware Timers:**
   - No LAPIC timer, PIT, or HPET calibration.
   - Execution is purely synchronous and deterministic.

3. **User Mode (Ring 3) & Privilege Transitions:**
   - GDT contains only Ring 0 code (`0x08`) and data (`0x10`) selectors.
   - User-mode code and data descriptors (`0x18` / `0x20` Ring 3) are omitted until user-space execution is introduced.
   - `sysret` / `syscall` MSRs (`STAR`, `LSTAR`, `FMASK`) are unconfigured.

4. **Exception Recovery & Return:**
   - All exceptions are treated as fatal panics.
   - Dynamic page fault handling (e.g. demand paging or copy-on-write) will be integrated with the VMM in subsequent milestones.

5. **Dynamic Memory Allocation (Heap):**
   - Exception handlers operate with zero heap dependencies, utilizing static storage and polling serial output.
