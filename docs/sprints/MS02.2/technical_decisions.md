# MS-02.2 Technical Decisions: UEFI Boot Validation & Parity

## 1. Architectural Principle: Boot Parity without Kernel Specialization

* **Decision:** Both legacy BIOS and UEFI firmware load the exact same higher-half ELF64 kernel binary (`build/aryntra_kernel.elf`) and jump to the exact same entry point (`_start` in `boot/entry.asm`).
* **Rationale:** Preserves the core design principle that firmware differences must be abstracted and resolved prior to kernel entry. No `if (UEFI)` branching or direct EFI runtime calls exist inside the kernel.

## 2. Disk Image Partitioning & Filesystem (WP-03)

* **Finding:** The existing 64 MiB MBR/FAT16 disk image (`build/aryntra_os.img`) constructed by `tools/build.py` with partition type `0x0E` and fallback EFI binary at `EFI/BOOT/BOOTX64.EFI` is directly discovered and booted by OVMF/EDK2 without modification.
* **Decision:** Retain the existing single-image layout. No transition to GPT, separate ESP partitions, or dual image builds is required.
* **ADR Requirement:** None (preserving existing image structure is ADR-exempt per Brief §7).

## 3. OVMF / EDK2 Firmware Discovery (WP-02)

* **Decision:** Implement cross-platform firmware discovery in `tools/build.py`:
  * **Windows:** Inspects QEMU installation directory (`share/edk2-x86_64-code.fd` and `share/edk2-i386-vars.fd`).
  * **Linux / CI:** Checks standard paths (`/usr/share/OVMF/`, `/usr/share/ovmf/`, `/usr/share/qemu/`).
  * **Override:** Supports `ARYNTRA_OVMF_CODE` and `ARYNTRA_OVMF_VARS` environment variables.
* **Safety:** OVMF code is mounted read-only (`if=pflash,readonly=on`), and a private writable copy of the variable store template is created in `build/ovmf_vars.fd`. The system exits with code `2` if firmware is missing and never silently falls back to BIOS.

## 4. Verification Orchestration & Timeout Handling (WP-04, WP-05)

* **Decision:** `run_uefi_verification()` monitors serial output over COM1 and terminates QEMU immediately upon detecting `[STATUS] System halted safely` or raises an error upon timeout (120s limit).
* **Parity:** Evaluates all eleven standard execution markers, ensuring strict semantic equivalence between BIOS and UEFI boot paths.