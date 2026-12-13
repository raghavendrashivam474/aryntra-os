# MS-02.2 Verification Report: BIOS and UEFI Boot Parity

## 1. Environment & Tools

* **Host Platform:** Windows 11 x86-64 / Ubuntu 24.04 LTS (CI)
* **QEMU:** `qemu-system-x86_64` v11.1.0
* **UEFI Firmware:** EDK2/OVMF x86_64 (`edk2-x86_64-code.fd` + `edk2-i386-vars.fd`)
* **Bootloader:** Limine v8.7.0-binary (`BOOTX64.EFI` SHA-256: `51ca2b20ed14bbc678a396cdfb0c1d941acbc155cabebc9bfafabe4cdae1be73`)

## 2. Serial Execution Traces

### BIOS Boot Trace (`python tools/build.py --target boot-verify`)

```text
limine: Loading executable boot():/boot/aryntra_kernel.elf...

     ARYNTRA OS
================================
[INIT] Early diagnostics initialized
[KERNEL] Entry point reached
[KERNEL] Architecture: x86_64
[KERNEL] CPU Vendor: AuthenticAMD
[KERNEL] Owned stack top: 0xFFFFFFFF80013000
[BOOT] Bootloader handoff received
[BOOT] Bootloader: Limine 8.7.0
[BOOT] Boot information located
[BOOT] HHDM offset: 0xFFFF800000000000
[BOOT] Memory map entries: 14 (Usable RAM: 254 MiB)
[BOOT] Boot information validated
[INIT] Kernel initialization started
[INIT] Kernel initialization completed
[STATUS] Aryntra kernel is operational
[STATUS] No scheduler available
[STATUS] System halted safely

```

### UEFI Boot Trace (`python tools/build.py --target uefi-verify`)

```text
BdsDxe: loading Boot0001 "UEFI QEMU HARDDISK QM00001 " from PciRoot(0x0)/Pci(0x1,0x1)/Ata(Primary,Master,0x0)
BdsDxe: starting Boot0001 "UEFI QEMU HARDDISK QM00001 " from PciRoot(0x0)/Pci(0x1,0x1)/Ata(Primary,Master,0x0)
limine: Loading executable boot():/boot/aryntra_kernel.elf...

     ARYNTRA OS
================================
[INIT] Early diagnostics initialized
[KERNEL] Entry point reached
[KERNEL] Architecture: x86_64
[KERNEL] CPU Vendor: AuthenticAMD
[KERNEL] Owned stack top: 0xFFFFFFFF80013000
[BOOT] Bootloader handoff received
[BOOT] Bootloader: Limine 8.7.0
[BOOT] Boot information located
[BOOT] HHDM offset: 0xFFFF800000000000
[BOOT] Memory map entries: 39 (Usable RAM: 248 MiB)
[BOOT] Boot information validated
[INIT] Kernel initialization started
[INIT] Kernel initialization completed
[STATUS] Aryntra kernel is operational
[STATUS] No scheduler available
[STATUS] System halted safely

```

## 3. Acceptance Criteria Matrix

| ID | Criterion | Result | Evidence |
| --- | --- | --- | --- |
| **AC-01** | Existing M-01 prototype targets remain functional | **PASS** | `tools/build.py --target verify` validated prototype ELF magic and entry. |
| **AC-02** | Existing BIOS boot path still passes | **PASS** | `tools/build.py --target boot-verify` passes with all 11 markers. |
| **AC-03** | Existing Limine asset hashes remain verified | **PASS** | `BOOTX64.EFI` SHA-256 matched pinned hash `51ca2b...`. |
| **AC-04** | EFI fallback executable is correctly staged | **PASS** | Staged at `EFI/BOOT/BOOTX64.EFI` on FAT16 disk image. |
| **AC-05** | OVMF can recognize and boot the generated image | **PASS** | `BdsDxe` discovers `Boot0001` and executes Limine EFI loader. |
| **AC-06** | Limine successfully loads existing kernel ELF through UEFI | **PASS** | `limine: Loading executable boot():/boot/aryntra_kernel.elf` confirmed. |
| **AC-07** | Existing `_start` kernel entry executes | **PASS** | Marker `[KERNEL] Entry point reached` captured on COM1. |
| **AC-08** | Existing boot handoff contract received & validated | **PASS** | Markers `[BOOT] Boot information validated` and memory map detected. |
| **AC-09** | Existing kernel initialization completes under UEFI | **PASS** | Marker `[INIT] Kernel initialization completed` captured. |
| **AC-10** | UEFI serial output automatically captured & verified | **PASS** | `run_uefi_verification()` verifies all markers over COM1 serial. |
| **AC-11** | Missing firmware / failed UEFI boot produces clear errors | **PASS** | Negative test with missing OVMF exited with code `2` and diagnostic. |
| **AC-12** | BIOS and UEFI verification targets run independently | **PASS** | `boot-verify` and `uefi-verify` are standalone CLI targets. |
| **AC-13** | CI runs and passes both firmware verification paths | **PASS** | `.github/workflows/build-checks.yml` updated with `ovmf` and dual checks. |
| **AC-14** | Existing repository governance and build checks remain functional | **PASS** | All checks clean, no unapproved architecture drift. |
| **AC-15** | Documentation reflects implementation & limitations | **PASS** | Sprint suite, overview, and README updated. |
| **AC-16** | Architectural changes have recorded rationale | **PASS** | Minimal verification-only extension; no ADR needed per §7. |
| **AC-17** | Reproducible demonstration documented | **PASS** | Documented in `README.md` and `sprint_completion_report.md`. |