# MS-02.1 Verification & Demonstration Report

## 1. Environment Baseline

* **Host OS:** Windows 11 (PowerShell 5.1)
* **CI OS:** Ubuntu 24.04 (GitHub Actions runner)
* **Python:** 3.13 (Windows) / 3.12 (CI)
* **Clang++ / LLD:** 22.1.8 (LLVM freestanding cross-compiler)
* **NASM:** 2.16.01
* **Rustc / Cargo:** 1.97.1 (Target: `x86_64-unknown-none`)
* **QEMU:** 11.1.0 (`qemu-system-x86_64`)
* **Limine Bootloader:** `v8.7.0` (pinned release)

## 2. Automated Test Execution Matrix

| Test Suite | Command | Verification Invariant | Result |
| :--- | :--- | :--- | :--- |
| M-01 Prototype Build | `python tools/build.py --target link` | Builds `aryntra_prototype.elf` | PASSED |
| M-01 Artifact Integrity | `python tools/build.py --target verify` | Verifies 64-bit ELF magic bytes & entry | PASSED |
| M-01 Negative Corruption | Corrupt header bytes `0..3` | Engine rejects corrupted artifact | PASSED |
| MS-02.1 Kernel Build | `python tools/build.py --target kernel` | Compiles & links `aryntra_kernel.elf` | PASSED |
| MS-02.1 Disk Image | `python tools/build.py --target image` | Builds MBR FAT16 `aryntra_os.img` | PASSED |
| MS-02.1 Boot Verification | `python tools/build.py --target boot-verify` | Headless QEMU serial marker scan | PASSED |
| Complete Pipeline | `python tools/build.py --target all` | End-to-end clean, build, test | PASSED |