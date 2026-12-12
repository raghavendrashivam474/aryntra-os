# M-01 Verification & Demonstration Report

## 1. Environment Verification
- **Host OS**: Windows 11 (PowerShell 5.1)
- **Python**: 3.13.14
- **Clang / LLD**: 22.1.8 (`x86_64-pc-windows-msvc` host, generating `x86_64-unknown-none-elf`)
- **Rust**: 1.97.1 (Target: `x86_64-unknown-none`)
- **NASM**: 2.16.01

## 2. Execution Log (Build & Verification)
```text
[*] Cleaning build artifacts...
[+] Clean complete.
[*] Assembling boot prototype (NASM -> ELF64)...
[+] Assembly built: boot_asm.o
[*] Compiling kernel prototype (Clang++ -> Freestanding ELF64)...
[+] C++ object built: kernel_cpp.o
[*] Compiling runtime prototype (Cargo -> no_std staticlib)...
[+] Rust staticlib built: libruntime_prototype.a
[*] Linking prototype binary (ld.lld -> ELF64 static executable)...
[+] Prototype artifact linked: aryntra_prototype.elf
[*] Verifying artifact integrity: aryntra_prototype.elf...
[+] ELF Magic bytes verified: 64-bit ELF format (7F 45 4C 46, Class 2)
    file format elf64-x86-64
    architecture: x86_64
    start address: 0x0000000000100000
[+] All verification checks PASSED successfully.

```

## 3. Negative Test Verification (AC-14)

Corrupting the first 4 bytes of `build/aryntra_prototype.elf` to `\x00\x00\x00\x00` and invoking `python tools/build.py --target verify` resulted in:

```text
[-] FAILED: File does not have valid ELF magic header!
Exit code: 1

```

Verified that corrupt artifacts fail CI and local verification immediately.

```