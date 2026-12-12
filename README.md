# Aryntra OS

Aryntra OS is an experimental, capability-oriented operating-system project targeting the x86-64 architecture.

## Current Milestone & Status

* **Current Milestone:** M-02 — Boot & Early Kernel Foundation
* **Current Microsprint:** MS-02.1 — Boot-to-Kernel Execution (`IMPLEMENTED`)
* **Baseline Milestones:**
  * M-00 — Repository Structure & Engineering Governance (`v-M-00`)
  * M-01 — Freestanding Toolchain & Build Infrastructure (`v-M-01`)

## Architecture Highlights

* **Hybrid Systems Stack:** C++ kernel core, Rust `no_std` systems runtime, NASM x86-64 assembly, and Python orchestration.
* **Boot Protocol:** Higher-half x86-64 execution via Limine (**ADR-0002**).
* **Isolation Boundary:** Bootloader protocol details isolated in `boot/handoff.cpp`; kernel consumes abstract `aryntra::boot::BootInfo`.
* **Early Diagnostics:** Polled 16550 UART serial output on `COM1` (`0x3F8`).

## Build & Execution Commands

```bash
# Clean, compile all targets, generate disk image, and run automated verification
python tools/build.py --target all --verbose

# Run automated headless boot verification in QEMU
python tools/build.py --target boot-verify

# Launch interactive QEMU session
python tools/build.py --target run

# Launch interactive QEMU session in debug mode (GDB stub on tcp::1234)
python tools/build.py --target debug

# Clean build artifacts
python tools/build.py --target clean

```

## Governance & Architecture Records

* **Core Architecture:** `docs/architecture/OVERVIEW.md`
* **Engineering Rules:** `docs/governance/ENGINEERING_RULES.md`
* **Toolchain Strategy:** `docs/decisions/ADR-0001-TOOLCHAIN-AND-BUILD-STRATEGY.md`
* **Boot Protocol:** `docs/decisions/ADR-0002-BOOTLOADER-AND-BOOT-PROTOCOL.md`
* **Microsprint Completion:** `docs/sprints/MS02.1/sprint_completion_report.md`

```