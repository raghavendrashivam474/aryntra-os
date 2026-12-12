# ADR-0001 — Toolchain & Build Infrastructure Strategy

## Status
Accepted

## Context
Aryntra OS is an experimental, capability-oriented operating system targeting the x86-64 architecture. Milestone `M-00` locked the core technology direction:
- Kernel: C++
- Systems & Capability Runtime: Rust-led
- Boot and Architecture-Specific Operations: Assembly
- Interoperability: C ABI where appropriate
- Engineering/Build/Test Tooling: Python
- Host Environment: Windows (PowerShell 5.1) and GitHub Actions (Ubuntu)

However, specific compiler, linker, target triple, and build orchestration selections were deliberately deferred to `M-01`.

Operating-system kernel and low-level runtime development requires **freestanding cross-compilation**:
1. Host Windows PE/COFF facilities must not leak into OS binaries.
2. C++, Rust, and Assembly artifacts must share a single, unified object and executable format (`elf64-x86-64`).
3. The build system must be deterministic, reproducible, support atomic sub-target compilation, run cleanly on Windows and Linux CI runners, and avoid complex multi-toolchain impedance mismatch.

## Decision
Aryntra OS adopts an **LLVM-led hybrid cross-compilation toolchain** orchestrated by a **Python 3 build engine**:

1. **Target Triple & Binary Format**:
   - Primary Architecture: `x86-64` (AMD64 / System V ABI)
   - Object & Executable Format: ELF64 (`elf64-x86-64`)
   - Target Triple: `x86_64-unknown-none-elf` (C++) / `x86_64-unknown-none` (Rust)

2. **C++ Freestanding Toolchain**:
   - Compiler: Clang / Clang++ (`clang++`)
   - Standard: C++20 (`-std=c++20`)
   - Freestanding Flags: `-ffreestanding -fno-builtin -fno-exceptions -fno-rtti -mno-red-zone -fno-stack-protector`

3. **Rust Systems & Capability Toolchain**:
   - Compiler: `rustc` / `cargo`
   - Target: `x86_64-unknown-none`
   - Profile: `no_std`, `panic = "abort"`, opt-level 2

4. **Assembly Toolchain**:
   - Assembler: NASM (`nasm -f elf64`) for standalone x86-64 assembly sources; Clang integrated assembler for inline/GNU-syntax assembly where appropriate.

5. **Linker & Binary Inspection**:
   - Linker: LLD ELF driver (`ld.lld`) with explicit linker scripts (`.ld`).
   - Inspection Tools: `llvm-readobj`, `llvm-objdump`.

6. **Build Orchestration**:
   - Engine: Native Python 3 build engine (`tools/build.py`), leveraging the locked project decision ("Python for engineering/build tooling").
   - Artifact Isolation: All compilation outputs and intermediate objects are strictly isolated under `build/` (excluded via `.gitignore`).
   - Clean Targets: Supports building individual subcomponents (`cpp`, `rust`, `asm`), combined linking (`link`), verification (`verify`), and full clean (`clean`).

## Alternatives Considered

1. **GNU-Led Approach (MinGW GCC & GNU Binutils on Windows)**:
   - *Evaluated*: Host probe revealed `x86_64-w64-mingw32` produces `coff-x86-64` (PE/COFF) objects and GNU `ld` supports only `i386pep`/`i386pe` emulations.
   - *Rejected*: Cannot link with Rust `x86_64-unknown-none` ELF staticlibs without building and maintaining a custom GCC cross-compiler (`x86_64-elf-gcc`) on both Windows and CI, creating high setup friction and poor reproducibility.

2. **CMake / Ninja Multi-Language Orchestration**:
   - *Evaluated*: CMake 3.29 is available on the host, but native CMake-Cargo FFI integration is notoriously brittle across operating systems, requiring complex `ExternalProject_Add` or custom command wrappers that obscure build errors.
   - *Deferred*: CMake remains an option for future host-side tooling if needed, but Python 3 directly satisfies all orchestration needs with zero extra dependencies.

3. **Make / Meson**:
   - *Rejected*: GNU Make on Windows requires MSYS2/MinGW environments; Meson requires additional Python package dependencies (pip install meson + ninja).

## Rationale
- **Uniform Cross-Target**: Clang and LLD natively support `x86_64-unknown-none-elf` on both Windows and Linux without separate cross-compiler binaries.
- **Zero FFI Friction**: LLD seamlessly links Clang ELF objects, NASM ELF objects, and Rust `staticlib` ELF archives using standard System V calling conventions.
- **Native Alignment**: Directly operationalizes the M-00 locked technology baseline without introducing extraneous dependencies.
- **Reproducibility**: Identical compiler flags, linker scripts, and Python orchestration execute deterministically across Windows and Linux CI runners.

## Consequences
- **Positive**:
  - Deterministic compilation of freestanding C++, Rust `no_std`, and x86-64 Assembly.
  - Zero host PE/COFF leakage into target binaries.
  - Fast, scriptable local builds via PowerShell 5.1 and Python 3.
  - Direct integration into GitHub Actions with minimal runner configuration.
- **Trade-offs / Requirements**:
  - Developers must have LLVM (`clang`, `ld.lld`), Rust (`rustup target add x86_64-unknown-none`), NASM, and Python 3 installed.
  - `tools/build.py` must be maintained as part of repository tooling.

## Implementation Impact
- `kernel/`: Freestanding C++ sources compiled with Clang.
- `runtime/`: Rust `no_std` crates compiled with Cargo/rustc.
- `boot/`: Assembly sources assembled with NASM.
- `tools/`: Host-side Python build and verification engine (`tools/build.py`).
- `.github/workflows/`: Extended with `build-checks.yml` to automate toolchain verification.

## References
- M-01 Engineering Brief: Toolchain & Build Infrastructure
- `docs/architecture/OVERVIEW.md` (Technology Direction Baseline)
- `docs/governance/DEVELOPMENT_WORKFLOW.md`