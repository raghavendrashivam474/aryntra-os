# Aryntra OS — Architecture Overview

This document establishes the architectural baseline of Aryntra OS as of Milestone `M-00`. It records approved architectural directions, defines core conceptual models, and explicitly identifies open engineering questions that remain to be resolved in future milestones.

## 1. Architectural State Definitions

To maintain strict engineering clarity, every architectural element in Aryntra OS is classified under one of four states:

- **`IMPLEMENTED`** — Functionality or infrastructure that currently exists, is verified, and is merged into `main`.
- **`LOCKED`** — Explicitly approved project decisions and baseline constraints that govern ongoing development.
- **`PROPOSED`** — Architectural ideas or candidate designs under active consideration that require evaluation and maintainer approval before adoption.
- **`DEFERRED`** — Intentionally postponed subsystems, features, or implementation details scheduled for subsequent milestones.

> **Truthfulness Rule:** No `LOCKED`, `PROPOSED`, or `DEFERRED` operating-system component may be described as `IMPLEMENTED` until working, verified code exists in the repository.

## 2. Project Philosophy (`LOCKED`)

Aryntra OS is an experimental, capability-oriented operating system designed to investigate how system software can provide adaptable, modular computing environments without forcing monolithic rewrites as requirements evolve.

The guiding engineering loop is:

**Observe friction → Understand the problem → Design the model → Experiment → Verify → Evolve.**

Rather than cloning an existing operating system feature by feature, Aryntra OS evolves through deliberate, verifiable engineering milestones.

## 3. Current Implementation Status (`M-00`)

| Area | Status | Notes |
|---|---|---|
| Monorepo directory structure & baseline `.gitignore` | `IMPLEMENTED` | Established in initial foundation (`1178369`) |
| Engineering governance, workflow & ADR process | `IMPLEMENTED` | Established in `M-00` |
| Automated repository integrity checks (CI) | `IMPLEMENTED` | Established in `M-00` |
| Hybrid technology direction (C++, Rust, Assembly, Python) | `LOCKED` | Approved baseline technology stack |
| Capability-oriented conceptual model & composable environments | `LOCKED` | Approved architectural direction |
| x86-64 initial target and QEMU-first validation | `LOCKED` | Approved initial platform direction |
| Toolchain & build system configuration | `IMPLEMENTED` | Established in `M-01` (LLVM, Rust no_std, NASM, Python engine) |
| Bootloader, kernel entry, memory management & runtime | `DEFERRED` | Not yet implemented; directories are currently placeholders |

## 4. Capability-Oriented Architecture (`LOCKED` Direction / `DEFERRED` Implementation)

Aryntra OS structures operating-system functionality around explicit **capabilities** rather than rigid, tightly coupled kernel subsystems.

The intended conceptual structure consists of:

1. **A stable OS core (`kernel/`):** Provides foundational hardware abstraction, low-level scheduling/execution primitives, and resource enforcement.
2. **A capability runtime and manager (`runtime/`):** Manages the lifecycle, registration, validation, and coordination of system capabilities.
3. **Shared capability contracts (`interfaces/`):** Defines clear, implementation-independent boundaries and protocols through which capabilities interact.
4. **Modular capabilities (`capabilities/`):** Encapsulate discrete operating-system functions with explicit resource ownership.
5. **Composable environments (`environments/`):** Combine capabilities, configurations, and policies into usable operating contexts.

### Controlled Capability Lifecycle (`LOCKED` Conceptual Model)

Capabilities are intended to operate under explicit resource ownership and lifecycle management. Over time, the capability manager and runtime will support controlled operations to ensure capabilities can be:

- **Discovered**
- **Validated**
- **Authorized**
- **Activated**
- **Invoked**
- **Suspended**
- **Replaced**
- **Detached**

## 5. Kernel and Systems-Runtime Technology Direction (`LOCKED`)

Aryntra OS uses a deliberate hybrid systems architecture within a single monorepo:

| Area | Selected Direction | Status |
|---|---|---|
| Kernel (`kernel/`) | C++ | `LOCKED` |
| Systems and capability runtime (`runtime/`) | Rust-led | `LOCKED` |
| Boot and architecture-specific operations (`boot/`, `kernel/`) | Assembly | `LOCKED` |
| Cross-language interoperability (`interfaces/`) | C-compatible interfaces where appropriate | `LOCKED` |
| Engineering and automation tools (`tools/`, `scripts/`) | Python | `LOCKED` |
| Initial CPU architecture | x86-64 | `LOCKED` |
| Primary emulator and validation target | QEMU | `LOCKED` |
| Version control and repository model | Git Monorepo | `LOCKED` |

Detailed boundaries and calling conventions between C++, Rust, and Assembly will be specified incrementally through future architectural work and ADRs.

## 6. Capability Contracts and Implementation Independence (`LOCKED` Principle)

A foundational principle of Aryntra OS is **implementation independence**:

- Capabilities are defined by the **contracts** they satisfy (`interfaces/`) and the security/resource invariants they uphold, not by the programming language used to write them.
- Future capability implementations may use different languages and execution models provided they conform to the defined contracts and security policies.
- **Architectural Safeguard:** Do not assume that every capability must be implemented as a dynamically loaded library. Loading mechanisms, static vs. dynamic binding, and isolation boundaries remain open for formal architectural design.

## 7. Composable Environments (`LOCKED` Conceptual Model)

Rather than restricting the system to a fixed set of hardcoded operating modes, Aryntra OS distinguishes three concepts:

- **Capability:** A discrete operating-system function or service.
- **Environment:** A structured composition of capabilities, configurations, and policies tailored to a class of work or interaction.
- **Mode:** A convenient user- or system-facing mechanism to activate or switch to a defined environment.

## 8. Terminal, Graphical Interaction, and First Manifestation Target (`LOCKED` Direction / `DEFERRED` Implementation)

The first functional manifestation of Aryntra OS across upcoming milestones is intended to demonstrate:

- Both **terminal** and **graphical** interaction (`shell/`).
- Both **BIOS** and **UEFI** boot support (`boot/`).
- An initial working **capability system** (`runtime/`, `interfaces/`, `capabilities/`).

All three areas are `LOCKED` architectural targets whose implementation is currently `DEFERRED` to subsequent milestones.

## 9. Current Architectural Uncertainties (`PROPOSED` / Open Questions)

The following architectural questions are intentionally **open** as of `M-00`. Contributors must not silently resolve these questions during implementation without an approved ADR:

1. **Kernel structure:** Monolithic versus hybrid kernel architecture.
2. **Boundary definition:** Precise boundary between C++ kernel responsibilities and Rust runtime/service responsibilities.
3. **Bootloader strategy:** Detailed selection between custom boot stages, existing boot protocols, or hybrid BIOS/UEFI loaders.
4. **Memory management:** Detailed physical/virtual memory-management architecture and ownership model across the C++/Rust boundary.
5. **Capability invocation:** Exact synchronous/asynchronous capability communication mechanisms and ABI contracts.
6. **Isolation model:** Process, address-space, or software-fault isolation implementation for capabilities.
7. **Build orchestration:** Detailed cross-compilation and multi-language build-system selection.

## 10. Future Architectural Directions (`DEFERRED`)

As Aryntra OS progresses beyond `M-00`, architectural design and experimentation will proceed through dedicated milestones:

- Establishing a deterministic cross-compilation toolchain and QEMU execution pipeline (`M-01`).
- Designing and verifying early boot handoff and core kernel initialization.
- Defining the first formal capability contract and runtime registry via ADRs.
- Experimenting with environment composition and shell interaction models.

To propose a resolution to an open architectural question or suggest an improvement to an existing decision, follow the [Architectural Change Procedure](../../CONTRIBUTING.md#8-architectural-change-procedure) and use the [ADR Template](../decisions/ADR_TEMPLATE.md).
