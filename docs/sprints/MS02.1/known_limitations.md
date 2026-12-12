# MS-02.1 Known Limitations & Carry-Forward Items

## 1. Deliberate Scope Limitations

* **BIOS Primary / UEFI Staged:** MS-02.1 validated the legacy BIOS boot path via SeaBIOS in QEMU. The FAT16 disk image structure already contains `/EFI/BOOT/BOOTX64.EFI`, but full OVMF UEFI verification is scheduled for MS-02.2.
* **Physical Memory Management:** Bootloader physical memory map entries are validated for presence, count, and usable RAM total, but a page frame allocator (bitmap or buddy allocator) is deferred to subsequent milestones.
* **Interrupts and Exceptions:** Hardware interrupts are held masked (`cli`), and an IDT/GDT exception framework is not yet installed. CPU faults trigger the fallback safe halt loop.
* **Scheduler & Processes:** No multitasking, scheduling, or user-space process facilities exist.
* **Diagnostics Interface:** Early diagnostics are strictly confined to `COM1` (`0x3F8`) UART serial output. Framebuffer console rendering is deferred.

## 2. Handoff to MS-02.2

MS-02.2 will expand on this foundation by adding:

* Full OVMF UEFI firmware validation.
* GDT and IDT exception handling with structured register dump on fault.
* Early physical memory frame allocator initialized from `aryntra::boot::BootInfo`.