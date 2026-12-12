### Progress Against the MS-02.1 Brief

**Implementation & Verification Status: 100% Complete (`15 / 15` Acceptance Criteria Met Locally)**

- **Code & Architecture:** 100% complete (`ADR-0002`, assembly entry, Limine handoff layer, higher-half linker script, UART serial driver, panic handler, kernel main, and Rust `no_std` FFI verification).
- **Build & Image Pipeline:** 100% complete (`tools/build.py` builds both the `M-01` prototype and `MS-02.1` bootable disk image `build/aryntra_os.img`, with automated headless QEMU verification).
- **Documentation & Sprint Artifacts:** 100% complete (`README.md`, `docs/architecture/OVERVIEW.md`, and all 4 formal sprint reports under `docs/sprints/MS02.1/`).
- **Remaining Workflow Step:** Only the Git closure workflow remains (staging, committing on `feat/ms02-1-boot-to-kernel`, pushing, opening/merging the PR into `main`, and tagging `v-MS-02.1`).

---

# Engineering Post-Implementation Report: `MS-02.1` — Boot-to-Kernel Execution

**To:** Senior Systems Engineering / Architecture Review  
**Branch:** `feat/ms02-1-boot-to-kernel` (Baseline: `7fd9835` / `M-01`)  
**Target Architecture:** `x86_64-unknown-none-elf` (Higher-Half Kernel @ `0xFFFFFFFF80000000`)  
**Status:** Verified Locally (Windows 11 + QEMU 11.1.0 + LLVM 22.1.8 + NASM 2.16.01 + Rust 1.97.1)

---

## 1. Executive Summary

In Milestone `M-01`, we proved that our freestanding cross-compilation toolchain (Clang++, NASM, Rust `no_std`, and `ld.lld` orchestrated by `tools/build.py`) could compile and statically link a multi-language ELF64 artifact (`aryntra_prototype.elf` at `0x100000`). However, that artifact was not bootable by firmware or a bootloader—it lacked a boot protocol header, higher-half virtual memory mapping, a valid hardware stack, and hardware I/O diagnostics.

In **`MS-02.1`**, we engineered a complete, reproducible **Boot-to-Kernel vertical slice** on `x86-64`. A real bootloader (**Limine v8.7.0**) boots from a generated MBR/FAT16 disk image (`build/aryntra_os.img`) in QEMU, sets up 64-bit long mode and 4-level paging with a Higher-Half Direct Map (HHDM), loads `aryntra_kernel.elf` at `0xFFFFFFFF80000000`, and transfers control to our assembly entry point (`_start`). The kernel switches to its own 64 KiB aligned stack, initializes the 16550A UART (`COM1`), validates the bootloader handoff and physical memory map through a decoupled C++ boundary, verifies cross-language execution into our Rust `no_std` runtime staticlib, reports operational status over serial, and halts deterministically.

Crucially, **zero `M-01` prototype files or verification checks were removed or weakened**—both pipelines coexist cleanly.

---

## 2. What Was Implemented & How

### 2.1 Bootloader & Protocol Selection (`docs/decisions/ADR-0002-BOOTLOADER-AND-BOOT-PROTOCOL.md`)
We evaluated three options:
1. Custom Stage-1/Stage-2 BIOS/UEFI bootloader in Assembly.
2. Multiboot2 + GRUB2 (`grub-mkrescue`).
3. **Limine Boot Protocol (v8.x)**.

**How we implemented it:**
We selected and locked **Limine (`v8.7.0-binary`)** via `ADR-0002`. Unlike Multiboot2 (which drops the CPU into 32-bit protected mode at `0x100000` and requires `grub-mkrescue`/`xorriso`/`mtools`, which are brittle on native Windows hosts), Limine transitions the CPU directly into **64-bit Long Mode**, maps the kernel into the higher half (`0xFFFFFFFF80000000`), establishes a Higher-Half Direct Map (`HHDM` at `0xFFFF800000000000`), provides a clean physical memory map, and supports both BIOS (`limine-bios.sys`) and UEFI (`BOOTX64.EFI`) from a standard FAT partition.

### 2.2 Dual Linker Architecture (`scripts/linker/kernel.ld` vs. `scripts/linker/prototype.ld`)
To honor the `M-01` preservation constraint, `scripts/linker/prototype.ld` (`0x100000`) was left completely untouched. We created `scripts/linker/kernel.ld` for the bootable kernel:
- **Virtual Base Address (VMA):** `0xFFFFFFFF80000000` (top 2 GiB `-mcmodel=kernel` space).
- **`.limine_requests` (`0xFFFFFFFF80000000`):** 8-byte aligned, kept via `KEEP(*(.limine_requests_start_marker))`, `KEEP(*(.limine_requests))`, `KEEP(*(.limine_requests_end_marker))` so `ld.lld` dead-strip / garbage collection never discards the bootloader request structs.
- **`.text` (`0xFFFFFFFF80001000`):** 4 KiB page-aligned executable code segment starting with `_start`.
- **`.rodata` (`0xFFFFFFFF80002000`):** 4 KiB page-aligned read-only data and diagnostic string literals.
- **`.data` & `.bss` (`0xFFFFFFFF80003000`):** 4 KiB page-aligned read-write data and zero-initialized memory, containing the 64 KiB kernel stack (`0xFFFFFFFF80003000` – `0xFFFFFFFF80013000`).

### 2.3 x86-64 Kernel Entry & CPU Initialization (`boot/entry.asm`)
Rather than trusting the bootloader's temporary stack or CPU flags indefinitely, `boot/entry.asm` performs deterministic hardware stabilization immediately at `_start`:
1. Executes `cli` (disable maskable interrupts) and `cld` (clear direction flag as required by the System V AMD64 ABI).
2. Loads `rsp` with `kernel_stack_top` (`0xFFFFFFFF80013000`), a dedicated 64 KiB stack reserved in `.bss` with `alignb 16`, and zeroes `rbp` to terminate stack backtraces cleanly.
3. Configures SSE hardware state (`CR0.EM = 0`, `CR0.MP = 1`, `CR4.OSFXSR = 1`, `CR4.OSXMMEXCPT = 1`) as a hardware safety invariant.
4. Executes `cpuid` (`eax = 0`) to extract the 12-character CPU vendor string (`ebx`, `edx`, `ecx` -> e.g., `AuthenticAMD` or `GenuineIntel`) into a static buffer.
5. Passes `rdi = cpu_vendor_str` and `rsi = kernel_stack_top` (System V AMD64 ABI) to `aryntra_boot_handoff_entry`.
6. Provides `.halt_loop` (`cli` / `hlt` / `jmp .halt_loop`) as an inescapable safety net if C++ ever returns.

### 2.4 Boot Protocol Quarantine & Handoff Translation (`boot/handoff.cpp` & `kernel/include/boot_info.hpp`)
To prevent bootloader-specific structures from leaking into the core kernel, **`boot/limine.h` is strictly quarantined inside `boot/handoff.cpp`**.
- `boot/handoff.cpp` declares the Limine Base Revision (`LIMINE_BASE_REVISION(2)`), `limine_bootloader_info_request`, `limine_hhdm_request`, and `limine_memmap_request`.
- `aryntra_boot_handoff_entry()` inspects the raw Limine responses, validates pointers, iterates over the memory map entries to count total regions and sum `LIMINE_MEMMAP_USABLE` bytes, and populates a clean, bootloader-agnostic `aryntra::kernel::BootInfo` struct:
  ```cpp
  struct BootInfo {
      const char* arch_name;
      const char* cpu_vendor;
      uint64_t    stack_top;
      const char* bootloader_name;
      const char* bootloader_version;
      uint64_t    hhdm_offset;
      uint64_t    memmap_entries;
      uint64_t    usable_ram_bytes;
      bool        base_revision_supported;
      bool        boot_info_valid;
  };
  ```
- It then transfers control to `kernel_main(const aryntra::kernel::BootInfo& boot_info)`.

### 2.5 Early UART 16550A Serial Driver (`kernel/serial.cpp` & `kernel/include/serial.hpp`)
Because no framebuffer or terminal subsystem exists at `MS-02.1`, early observability relies on `COM1` (`0x3F8`):
- Implemented inline assembly `outb(uint16_t port, uint8_t val)` and `inb(uint16_t port)`.
- Configured `COM1`: disabled UART interrupts (`IER = 0x00`), enabled `DLAB` (`LCR = 0x80`), set baud divisor to `1` (`115200` baud), configured `8N1` framing (`LCR = 0x03`), enabled and cleared 14-byte FIFOs (`FCR = 0xC7`), and asserted `DTR | RTS | OUT2` (`MCR = 0x0B`).
- Implemented polling transmission waiting for Line Status Register bit 5 (`LSR & 0x20`, Transmit Holding Register Empty), plus zero-allocation formatters for strings, 64-bit hex (`0x...`), and unsigned 64-bit decimal integers.

### 2.6 Early Kernel Main, Rust FFI Validation, and Panic Handling (`kernel/main.cpp` & `kernel/panic.cpp`)
- `kernel_main()` initializes `Serial::init()` as its very first instruction, prints the `ARYNTRA OS` banner, and logs CPU architecture, vendor, and stack pointer.
- Validates `boot_info.boot_info_valid`. If any mandatory Limine response (base revision, HHDM, memory map, or usable RAM > 0) is missing or corrupt, it invokes `aryntra::kernel::panic("<reason>")`, which emits a structured `[PANIC]` block over `COM1` and halts the CPU (`cli; hlt`).
- Invokes `aryntra_runtime_ping()` across the `extern "C"` ABI boundary into `libruntime_prototype.a` (Rust `no_std`) and verifies the magic return value `0x4152594E` (`"ARYN"`). If the FFI contract fails, it panics immediately.
- Logs `[STATUS] Aryntra kernel is operational`, `[STATUS] No scheduler available`, and `[STATUS] System halted safely` before entering `halt_forever()`.

### 2.7 Pure-Python FAT16 Disk Image Builder & Automated Boot Verifier (`tools/build.py`)
To make image creation 100% deterministic across Windows and Linux without requiring external disk mounting tools (`mtools`, `losetup`, `wsl`, or Administrator privileges):
- `tools/build.py` downloads and caches pinned Limine `v8.7.0-binary` artifacts in `build/limine-cache/` and verifies their **SHA-256 digests** before every build.
- Dynamically constructs a **64 MiB MBR-partitioned FAT16 disk image** (`build/aryntra_os.img`) in pure Python, writing the partition table, BIOS Parameter Block (BPB), FAT tables, VFAT Long File Name directory entries, `/limine.conf`, `/boot/limine-bios.sys`, `/boot/aryntra_kernel.elf`, and `/EFI/BOOT/BOOTX64.EFI`.
- Invokes `limine bios-install build/aryntra_os.img` (using `limine.exe` on Windows or compiling `limine.c` on Linux/macOS) to embed the Stage 1/Stage 2 BIOS boot code.
- Provides `--target boot-verify`, which spawns `qemu-system-x86_64 -drive format=raw,file=build/aryntra_os.img -serial stdio -display none -no-reboot -no-shutdown`, captures real-time serial output, asserts all 11 mandatory boot/kernel/status markers and absence of `[PANIC]`, and terminates QEMU cleanly once `[STATUS] System halted safely` is reached.

---

## 3. Problems Encountered, Root Causes, and How We Mitigated Them

During implementation and bring-up on Windows 11, we hit five concrete systems-engineering issues. Below is the raw technical breakdown of each failure and how we fixed it.

### Problem 1: Silent Early Triple Fault (`#UD` Invalid Opcode) Before Any Serial Output
- **What Happened:** When we first booted `aryntra_kernel.elf` via Limine in QEMU, Limine printed `Loading executable boot():/boot/aryntra_kernel.elf...` and then QEMU went completely silent—not a single byte arrived on `COM1`.
- **Root Cause Investigation:** We inspected the disassembly of `boot_handoff.o` and `kernel_main.o` generated by `clang++ --target=x86_64-unknown-none-elf -O2 / default`. In `aryntra_boot_handoff_entry`, zero-initializing the `BootInfo info{};` struct caused Clang to emit 128-bit SSE vector instructions:
  ```nasm
  xorps  %xmm0, %xmm0
  movaps %xmm0, -0x20(%rbp)
  ```
  At kernel entry, SSE instructions are illegal if `CR0.EM` (Emulation) is set or `CR4.OSFXSR` is `0`. Executing `xorps` inside `aryntra_boot_handoff_entry`—which ran *before* `kernel_main` called `Serial::init()`—immediately raised an Invalid Opcode (`#UD`, Exception Vector 6). Because no IDT is installed in `MS-02.1`, the `#UD` escalated into a `#DF` (Double Fault) and then a Triple Fault / CPU shutdown before `COM1` was ever touched.
- **How We Mitigated It (Defense-in-Depth):**
  1. **Compiler Enforcement:** Added `-mgeneral-regs-only` to `KERNEL_CXXFLAGS` in `tools/build.py`. This instructs Clang's backend to strictly use general-purpose registers (`rax`–`r15`) and never emit `xmm`/`ymm`/`zmm` floating-point or vector instructions in kernel code.
  2. **Hardware Initialization:** Updated `boot/entry.asm` to explicitly enable SSE in hardware before calling C++ (`mov rax, cr0; and ax, 0xFFFB; or ax, 0x0002; mov cr0, rax` and `mov rax, cr4; or ax, (3 << 9); mov cr4, rax`).

### Problem 2: Limine Stage 2 Failing to Locate `/boot/limine-bios.sys` and `/boot/aryntra_kernel.elf` on 8.3 FAT16
- **What Happened:** On our first disk image boot, Limine's MBR code loaded, but Stage 2 failed to find `/limine.conf` or `/boot/aryntra_kernel.elf`.
- **Root Cause Investigation:** Our first pass of the pure-Python FAT16 image writer only created classic 32-byte DOS 8.3 directory entries (`LIMINE~1.CON`, `LIMINE~1.SYS`, `ARYNTR~1.ELF`). However, Limine's filesystem driver searches for the exact full filenames (`limine.conf` has a 4-char extension; `limine-bios.sys` has an 11-char base name; `aryntra_kernel.elf` has a 14-char base name). Without VFAT Long File Name (LFN) records in the directory cluster, Limine could only see the truncated 8.3 aliases and returned file-not-found.
- **How We Mitigated It:** We implemented full **VFAT Long File Name (LFN)** support in `tools/build.py`:
  - Implemented the standard VFAT 8.3 checksum algorithm (`((checksum & 1) << 7) + (checksum >> 1) + byte`).
  - Encoded each filename into UCS-2LE (UTF-16LE), padded with `0x0000` null terminators and `0xFFFF` fill words, sliced into 13-character chunks, and emitted 32-byte LFN entries (attribute `0x0F`) in reverse order (`0x40 | N` down to `1`) immediately preceding the corresponding 32-byte 8.3 entry. Limine immediately resolved `/limine.conf`, `/boot/limine-bios.sys`, and `/boot/aryntra_kernel.elf`.

### Problem 3: 16550A UART Loopback Self-Test Hang in QEMU
- **What Happened:** After fixing the SSE `#UD`, the kernel entered `Serial::init()` and hung indefinitely before printing the banner.
- **Root Cause Investigation:** Standard OSDev tutorials often include a UART loopback test (setting `MCR = 0x1E`, writing `0xAE` to `0x3F8`, and spinning in `while (!(inb(PORT + 5) & 0x01))` waiting for Data Ready). Under headless QEMU (`-serial stdio`) with FIFO reset flags (`FCR = 0xC7`), polling or reading without draining/synchronizing caused the loopback check to block or fail unpredictably.
- **How We Mitigated It:** Replaced the blocking loopback spin-wait with direct, deterministic 16550A register initialization (`IER=0x00`, `LCR=0x80`, Divisor=`1` for 115200 baud, `LCR=0x03` for 8N1, `FCR=0xC7`, `MCR=0x0B`) and guarded every character write by polling `LSR & 0x20` (Transmit Holding Register Empty). Serial output became 100% reliable.

### Problem 4: PowerShell 5.1 UTF-8 Byte Order Mark (`EF BB BF`) Breaking `ld.lld` and `nasm`
- **What Happened:** When generating `scripts/linker/kernel.ld` and `boot/entry.asm` on Windows PowerShell 5.1 using `Set-Content -Encoding UTF8`, `ld.lld` aborted with:
  ```text
  ld.lld: error: scripts/linker/kernel.ld:1: unknown directive: ∩
  ```
  and `nasm` emitted `warning: label alone on a line without a colon`.
- **Root Cause Investigation:** Windows PowerShell 5.1's `Set-Content -Encoding UTF8` writes a 3-byte UTF-8 BOM (`0xEF 0xBB 0xBF` — which renders as `∩╗┐` in CP437) at byte offset 0. `ld.lld`'s linker script parser does not strip UTF-8 BOMs and treated `0xEF 0xBB 0xBF/*` as an unknown directive.
- **How We Mitigated It:** Stopped using `Set-Content -Encoding UTF8` and wrote all source, assembly, linker, and markdown files via `.NET`'s `System.Text.UTF8Encoding($false)` (`[System.IO.File]::WriteAllText(..., New-Object System.Text.UTF8Encoding($false))`), guaranteeing clean UTF-8 without BOM across the entire repo.

### Problem 5: Limine `v8.7.0-binary` Asset Acquisition on Windows & Linux CI
- **What Happened:** Attempting to fetch `limine-8.7.0.zip` from GitHub's `/releases/download/v8.7.0-binary/` endpoint returned HTTP `404 Not Found`.
- **Root Cause Investigation:** The Limine project publishes prebuilt bootloader binaries (`limine-bios.sys`, `BOOTX64.EFI`, `limine.exe`, `limine.c`, `limine.h`) directly into dedicated `-binary` branches/tags (`v8.7.0-binary`) in their Git repository rather than attaching `.zip` archives to GitHub Release objects.
- **How We Mitigated It:** Updated `tools/build.py` (`ensure_limine_assets()`) to fetch the 5 exact files directly from `https://raw.githubusercontent.com/limine-bootloader/limine/v8.7.0-binary/<file>`, cache them in `build/limine-cache/`, and verify each file against a hardcoded **SHA-256 cryptographic hash dictionary** before use. If any file is tampered with or corrupted, the build aborts immediately.

---

## 4. Verified Runtime Evidence

Running `python tools/build.py --target boot-verify` produces and validates the exact serial transcript below:

```text
limine: Loading executable `boot():/boot/aryntra_kernel.elf`...
================================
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

---

## 5. Next Step: Git Commit, PR, and Milestone Closure

Whenever you are ready to finalize the repository state on GitHub, run this next small PowerShell block to stage, inspect, and commit our changes on `feat/ms02-1-boot-to-kernel`:

```powershell
git add .
git status
```