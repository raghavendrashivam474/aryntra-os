# ADR-0002 - Bootloader Selection and Boot Handoff Protocol

## Status

Accepted

## Context and Problem Statement

Milestone `M-01` established Aryntra OS's freestanding `x86-64` cross-compilation toolchain (`clang++`, `ld.lld`, `nasm`, `rustc`/`cargo`, and `tools/build.py`), producing a compile-and-link verification artifact (`build/aryntra_prototype.elf`). However, `aryntra_prototype.elf` is not bootable and cannot be executed by system firmware or a bootloader.

Microsprint `MS-02.1` ("Boot-to-Kernel Execution") requires establishing a reproducible boot path from firmware and bootloader execution into the actual Aryntra `x86-64` kernel in QEMU. To achieve this without compromising future architectural flexibility or breaking the `M-01` baseline, the project must:

1. Select a bootloader and boot protocol capable of loading an `elf64-x86-64` kernel image.
2. Define a strict isolation boundary between bootloader-specific protocol structures and Aryntra's internal kernel initialization contract.
3. Establish a deterministic assembly entry point, stack initialization, and linker layout for the bootable kernel while preserving `build/aryntra_prototype.elf` for `M-01` regression verification.
4. Stage BIOS and UEFI firmware validation cleanly across `MS-02.1` and `MS-02.2`.

## Evaluation Criteria

Candidate boot approaches were evaluated against the following engineering criteria:

1. **x86-64 Execution Mode**: Does the bootloader hand off control directly in 64-bit Long Mode (`x86_64`), or does it require manual 16/32-bit assembly trampolines?
2. **BIOS and UEFI Compatibility**: Can the mechanism support both legacy BIOS and UEFI firmware paths using the same kernel binary?
3. **ELF64 Kernel Loading**: Does it natively load `elf64-x86-64` binaries produced by `clang++` and `ld.lld` under `ADR-0001`?
4. **Boot Information & Memory Map Quality**: Does it provide structured, validated memory map, Higher-Half Direct Map (HHDM), and bootloader metadata?
5. **QEMU Compatibility**: Does it execute deterministically in headless and interactive QEMU (`qemu-system-x86_64`)?
6. **Cross-Platform Build Reproducibility (Windows + Linux CI)**: Can bootable images be built deterministically from Python on both Windows PowerShell and Ubuntu GitHub Actions without fragile external toolchains?
7. **Documentation Quality & Maintenance Surface**: Is the protocol specification clear, versioned, and actively maintained?
8. **Future Bootloader Replaceability**: Can bootloader-specific structures be isolated behind a narrow translation layer?

## Options Considered

### Option 1: Limine Bootloader and Limine Boot Protocol

Limine is a modern, portable `x86-64` bootloader supporting both BIOS and UEFI firmware and native `elf64-x86-64` higher-half kernel loading via a declarative request/response protocol.

- **Advantages**:
  - Transfers control directly in **64-bit Long Mode** with paging enabled, a valid GDT, interrupts disabled, and a well-defined Higher-Half Direct Map (HHDM).
  - Supports **both BIOS and UEFI** from a single `elf64-x86-64` kernel binary and a single `limine.conf`.
  - Provides clean, 64-bit aligned C/C++ structures for protocol base revision verification, bootloader identification, physical memory map, and HHDM offset.
  - Allows deterministic raw FAT disk image construction in pure Python + single-file C installer (`limine.c` compiled via existing `clang`), removing any dependency on `grub-mkrescue`, `mtools`, or `xorriso` on Windows.
- **Disadvantages**:
  - Requires vendoring or fetching pinned Limine bootloader stage binaries (`limine-bios.sys`, `limine-bios-cd.bin`, `BOOTX64.EFI`) and `limine.h`.
  - Protocol revisions must be explicitly pinned to prevent upstream breaking changes.

### Option 2: GRUB 2 with Multiboot2 Protocol

GRUB 2 loading an ELF image containing a Multiboot2 header.

- **Advantages**:
  - Widely documented legacy standard in hobbyist OS development.
  - Pre-installed packages available on many Linux distributions.
- **Disadvantages**:
  - **32-bit Entry Limitation**: Standard Multiboot2 transfers control in **32-bit Protected Mode (`i386`)** without paging. The kernel must maintain 32-bit assembly bootstrap code, temporary page tables, and a 32-to-64-bit long-mode trampoline before any 64-bit C++ or Rust code can execute.
  - **Poor Windows Host Reproducibility**: Generating a bootable GRUB image requires `grub-mkrescue`, `xorriso`, and GNU `mtools`, which are not natively available on Windows without MSYS2/WSL wrappers.
  - **Complex Tag Parsing**: Boot information is passed as an unaligned variable-length 32-bit byte stream requiring manual pointer arithmetic.

### Option 3: Direct UEFI Boot (`BOOTX64.EFI` PE32+ Application)

Compiling the kernel or a custom loader as a UEFI PE32+ application launched directly by OVMF firmware.

- **Advantages**:
  - Enters directly in 64-bit Long Mode via UEFI firmware.
  - No third-party bootloader dependency on UEFI systems.
- **Disadvantages**:
  - **No BIOS Support**: Cannot satisfy Aryntra OS's locked first-manifestation requirement for both BIOS and UEFI boot support without writing a separate legacy BIOS bootloader from scratch.
  - **Toolchain Divergence**: Requires compiling a PE32+/COFF (`x86_64-unknown-windows` / `efi_application`) stub rather than using the `elf64-x86-64` pipeline established in `ADR-0001`, or writing and maintaining a custom UEFI-to-ELF64 loader in `MS-02.1`.
  - **External Firmware Dependency**: Always requires external OVMF (`OVMF_CODE.fd`) firmware files for every QEMU execution.

## Decision

Aryntra OS selects **Option 1: Limine (pinned to Limine v8.x protocol/release)** as the bootloader and boot protocol for `M-02`, subject to the following architectural constraints:

1. **Strict Boot Handoff Isolation Boundary**:
   - Only the boot handoff translation unit (`boot/handoff.cpp` and `boot/limine.h`) may reference Limine protocol headers or structures.
   - `boot/handoff.cpp` validates the Limine base revision and responses, converts them into Aryntra's internal, bootloader-agnostic `aryntra::boot::BootInfo` structure (`kernel/include/boot_info.hpp`), and passes `const aryntra::boot::BootInfo&` to `aryntra::kernel::kernel_main()`.
   - Kernel subsystems (`kernel/*`, `runtime/*`) are strictly forbidden from including `limine.h`.

2. **Deterministic Assembly Entry Point & Owned Stack (`boot/entry.asm`)**:
   - The kernel entry symbol `_start` (`aryntra_kernel_entry`) immediately masks interrupts (`cli`), clears the direction flag (`cld`), switches `RSP` to a dedicated 16-byte-aligned 64 KiB kernel boot stack in `.bss` (rather than relying on the bootloader's temporary stack), zeroes `RBP`, and invokes `aryntra_boot_handoff_entry()`.
   - If control ever returns from `aryntra_boot_handoff_entry()`, `_start` enters an unconditional safe halt loop (`cli; hlt; jmp`).

3. **Preservation of M-01 Prototype Artifact and Dual Linker Scripts**:
   - `boot/prototype.asm`, `kernel/prototype.cpp`, `scripts/linker/prototype.ld`, and `build/aryntra_prototype.elf` are preserved intact so all `M-01` build and negative verification checks continue passing.
   - The bootable kernel is linked as `build/aryntra_kernel.elf` using `scripts/linker/kernel.ld` at the canonical higher-half virtual base `0xFFFFFFFF80000000` (`-mcmodel=kernel`).

4. **Reproducible Disk Image Generation (`build/aryntra_os.img`)**:
   - `tools/build.py` constructs a deterministic MBR-partitioned FAT16/FAT32 disk image (`build/aryntra_os.img`) in pure Python, populates `/limine.conf`, `/boot/limine/limine-bios.sys`, `/EFI/BOOT/BOOTX64.EFI`, and `/boot/aryntra_kernel.elf`, and installs the Limine BIOS boot stage using the single-file `limine.c` deployment tool compiled by the host `clang`.

5. **Firmware Staging (BIOS in MS-02.1, UEFI in MS-02.2)**:
   - `MS-02.1` establishes and verifies the **BIOS** boot path in QEMU (`qemu-system-x86_64` with SeaBIOS).
   - While the generated disk image structure is designed to accommodate `/EFI/BOOT/BOOTX64.EFI`, full OVMF UEFI firmware boot validation is explicitly staged for `MS-02.2`.

## Rationale

- **Direct Alignment with ADR-0001**: Limine loads the exact `elf64-x86-64` output produced by `clang++`, `nasm`, `rustc`, and `ld.lld` without introducing a 32-bit compiler target or PE/COFF conversion step.
- **Zero Fragile Host Dependencies**: Constructing the bootable disk image in Python + Clang avoids requiring `xorriso`, `grub-mkrescue`, or `mtools` on Windows while remaining 100% identical on Ubuntu GitHub Actions runners.
- **Architectural Cleanliness**: Entering directly in 64-bit Long Mode avoids throwaway 32-bit trampoline code while the `aryntra::boot::BootInfo` boundary ensures Limine can be replaced in the future without modifying `kernel/main.cpp` or downstream subsystems.

## Consequences

- **Positive**:
  - Reproducible one-command build, image creation, and headless QEMU verification across Windows and Linux CI.
  - Clean separation between `boot/` (protocol translation) and `kernel/` (architecture and OS initialization).
  - Full preservation of `M-01` build targets and CI checks.
- **Known Limitations**:
  - `MS-02.1` validates the BIOS firmware path only; UEFI (OVMF) validation is deferred to `MS-02.2`.
  - Early memory map validation verifies the presence, count, and usable byte total of physical memory regions, but does not implement a physical frame allocator (deferred to subsequent milestones).
  - Early diagnostics are deliberately restricted to `COM1` (`0x3F8`) serial output.

## Future Migration Considerations

To migrate to another bootloader (such as a custom UEFI/BIOS loader or Multiboot2 shim) in a future milestone:
1. Replace `boot/handoff.cpp`, `boot/entry.asm`, and the image packager in `tools/build.py`.
2. Populate the existing `aryntra::boot::BootInfo` contract.
3. `kernel/main.cpp`, `kernel/serial.cpp`, `kernel/panic.cpp`, and `runtime/` require zero source modifications.

## Implementation Impact

- `boot/limine.h`: Pinned Limine boot protocol header (v8.x).
- `boot/limine.conf`: Bootloader configuration specifying the Aryntra OS entry and `/boot/aryntra_kernel.elf`.
- `boot/entry.asm`: 64-bit ELF entry point (`_start`), 64 KiB aligned stack setup in `.bss`, and fail-safe halt loop.
- `boot/handoff.cpp`: Limine request declarations, protocol validation, and translation into `aryntra::boot::BootInfo`.
- `kernel/include/boot_info.hpp`: Bootloader-independent handoff contract.
- `kernel/include/serial.hpp` & `kernel/serial.cpp`: Early `COM1` (`0x3F8`) serial diagnostics.
- `kernel/include/panic.hpp` & `kernel/panic.cpp`: Early validation failure reporting and controlled halt.
- `kernel/main.cpp`: Actual Aryntra `x86-64` early kernel initialization sequence.
- `scripts/linker/kernel.ld`: Higher-half (`0xFFFFFFFF80000000`) linker script for `build/aryntra_kernel.elf`.
- `tools/build.py`: Extended to build `aryntra_kernel.elf`, generate `build/aryntra_os.img`, and execute/verify in QEMU while preserving `build/aryntra_prototype.elf`.

## References

- `docs/decisions/ADR-0001-TOOLCHAIN-AND-BUILD-STRATEGY.md`
- `docs/architecture/OVERVIEW.md`
- Limine Boot Protocol Specification (v8.x)
