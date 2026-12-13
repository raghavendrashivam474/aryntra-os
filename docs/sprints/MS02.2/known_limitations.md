# MS-02.2 Known Limitations & Forward Roadmap

## 1. Memory Map Entry Granularity
* **Observation:** Under legacy BIOS (SeaBIOS), Limine reports 14 memory map entries (254 MiB usable). Under UEFI (OVMF), Limine reports 39 memory map entries (248 MiB usable) due to ACPI NVS, runtime service code/data, and boot service memory regions created by UEFI firmware.
* **Impact:** Handled transparently by the existing BootInfo memory map parser. Full page-level classification and reclamation of boot service regions will be addressed in **MS-02.3 (PMM/VMM)**.

## 2. ACPI Table Resolution
* **Status:** Neither BIOS RSDP nor UEFI RSDP pointers are parsed by the kernel yet.
* **Roadmap:** ACPI discovery and power management will be implemented in **MS-02.5**.

## 3. Interrupts & Fault Handlers
* **Status:** CPU interrupts remain explicitly disabled (cli) at kernel entry and throughout the safe halt loop (cli; hlt).
* **Roadmap:** GDT, TSS, IDT, and exception triage will be implemented in **MS-02.4**.
