# Aryntra OS — MS-03.1 Sprint Brief
**Milestone:** MS-03.1 — Interrupt & Timer Infrastructure  
**Status:** In Progress  
**Target Tag:** `v-M-03.1`  

---

## 1. Objectives
1. Implement Local APIC feature detection, MSR base discovery, uncacheable MMIO virtual mapping, and spurious vector setup.
2. Implement I/O APIC MMIO access and redirection table entry masking/routing.
3. Build a robust IRQ registration and dispatch subsystem (`irq_dispatcher`) coexisting with existing CPU exception handlers.
4. Configure the Local APIC Timer (one-shot/periodic), register its IRQ handler, and maintain a monotonic tick counter.
5. Provide safe interrupt enablement (`sti`) and verify repeated timer delivery under both BIOS and UEFI QEMU environments.

---

## 2. Acceptance Criteria Tracking
- [x] **AC-01:** Existing interrupt and exception architecture audited.
- [x] **AC-02:** Vector allocation policy documented.
- [x] **AC-03:** IRQ dispatch contract documented.
- [x] **AC-04:** Controller initialization and acknowledgement responsibilities documented.
- [x] **AC-05:** Architectural decisions captured in ADR-0003.
- [ ] **AC-06:** Local APIC availability detected safely via CPUID.
- [ ] **AC-07:** Local APIC initialization verified.
- [ ] **AC-08:** I/O APIC discovery/MMIO mapping implemented.
- [ ] **AC-09:** Required MMIO mappings validated with `NO_CACHE`.
- [ ] **AC-10:** Interrupt routing configured safely.
- [ ] **AC-11:** Spurious interrupt handled without EOI.
- [ ] **AC-12:** Hardware IRQ vectors distinct from exception vectors.
- [ ] **AC-13:** Handler registration validated.
- [ ] **AC-14:** Hardware IRQ dispatch operational.
- [ ] **AC-15:** End-of-Interrupt (EOI) acknowledgement verified.
- [ ] **AC-16:** Unexpected interrupts safely triaged.
- [ ] **AC-17:** Local APIC timer initialized.
- [ ] **AC-18:** Timer IRQ registration succeeds.
- [ ] **AC-19:** Repeated timer interrupts observed.
- [ ] **AC-20:** Tick count increases monotonically.
- [ ] **AC-21:** Timer diagnostics collected outside interrupt handler.
- [ ] **AC-22:** Existing exception handling remains functional.
- [ ] **AC-23:** Existing PMM/VMM tests remain functional.
- [ ] **AC-24:** BIOS verification passes.
- [ ] **AC-25:** UEFI verification passes.
- [ ] **AC-26:** CI pipeline passes.
- [ ] **AC-27:** Known limitations documented.
- [ ] **AC-28:** Reproducible demonstration documented.
- [ ] **AC-29:** Git governance and tag naming satisfied.
