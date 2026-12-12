## M-01 Known Limitations & Carry-Forward Items

### 1. Deliberate Scope Limitations
- **No Bootloader / Bootable Media**: The prototype artifact `aryntra_prototype.elf` is a linked ELF validation binary. It does not contain a multiboot/UEFI header, partition table, or bootloader stub (scheduled for M-02).
- **No QEMU Execution**: While QEMU is the primary project emulator, M-01 strictly focuses on compilation, linking, and artifact format correctness.
- **Stub Functionality**: Prototype functions in `boot/prototype.asm`, `kernel/prototype.cpp`, and `runtime/src/lib.rs` are minimal verification stubs and will be replaced with real kernel/runtime initialization in subsequent sprints.

### 2. Handoff to Milestone M-02
- Milestone M-02 will implement early bootloader handoff (Multiboot2 / Limine / UEFI) and initial kernel entry point execution in QEMU.