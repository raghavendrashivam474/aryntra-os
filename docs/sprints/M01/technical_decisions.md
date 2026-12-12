# M-01 Technical Decisions & Architecture Notes

## 1. Toolchain Architecture
Aryntra OS establishes an LLVM-led cross-compilation pipeline:
- **C++ Compiler**: Clang++ with explicit `--target=x86_64-unknown-none-elf` and freestanding hardening flags (`-ffreestanding -fno-builtin -fno-exceptions -fno-rtti -mno-red-zone -fno-stack-protector`).
- **Rust Toolchain**: `rustc` / `cargo` with target `x86_64-unknown-none` emitting a `staticlib`.
- **Assembler**: NASM with `-f elf64`.
- **Linker**: LLD (`ld.lld`) with custom linker script (`scripts/linker/prototype.ld`).

## 2. ABI & Calling Conventions
- System V AMD64 ABI is used across all compilation units.
- Boundary between C++ kernel prototype and Rust runtime prototype uses `extern "C"` functions with fixed-width integer types (`int` / `i32`).

## 3. Build Engine Architecture (`tools/build.py`)
- Python 3 standard library only (`subprocess`, `shutil`, `pathlib`, `argparse`).
- Auto-detects tools on standard system PATH as well as local `$HOME/Tools/LLVM/bin`.
- Fully isolated build outputs placed in `build/` (excluded from Git).