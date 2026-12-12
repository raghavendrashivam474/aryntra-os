# Aryntra OS

An experimental, capability-oriented operating system exploring modular system services, composable environments, and implementation-independent execution.

## Vision

Aryntra OS explores what an operating system should provide to humans through a modular, adaptable and capability-oriented architecture.

Rather than simply reproducing existing operating systems, the project investigates their underlying abstractions, identifies limitations and experiments with alternative approaches.

## Architectural Direction

The current architectural direction includes:

- A C++ kernel.
- A Rust-led systems and capability runtime.
- Assembly for boot and architecture-specific operations.
- Language-independent capability contracts.
- Composable environments built from capabilities.
- QEMU-first development and validation.
- x86-64 as the initial architecture target.

These are architectural directions under development, not claims of completed functionality.

## Engineering Philosophy

Observe friction → understand the problem → design the model → experiment → verify → evolve.

The project prioritizes deliberate engineering decisions, documented architecture and reproducible milestones.

## Development Status

**Stage:** Engineering Foundation (M-00)

The repository and initial engineering workspace are being established. Kernel implementation and boot infrastructure have not yet been completed.

## Repository Structure

| Directory | Responsibility |
|---|---|
| `boot/` | Boot infrastructure |
| `kernel/` | Kernel implementation |
| `runtime/` | Capability runtime |
| `interfaces/` | Shared system contracts |
| `capabilities/` | Capability implementations |
| `environments/` | Composable environment definitions |
| `shell/` | Terminal and graphical interfaces |
| `tools/` | Engineering tools |
| `tests/` | Testing infrastructure |
| `docs/` | Architecture and engineering documentation |
| `scripts/` | Build and automation scripts |
| `.github/` | GitHub workflows and templates |

## Documentation & Governance

- [Contributing Guide](CONTRIBUTING.md)
- [Architecture Overview](docs/architecture/OVERVIEW.md)
- [Architecture Decision Record (ADR) Template](docs/decisions/ADR_TEMPLATE.md)
- [Development Workflow](docs/governance/DEVELOPMENT_WORKFLOW.md)
- [Engineering Rules](docs/governance/ENGINEERING_RULES.md)
- [Sprint Lifecycle](docs/governance/SPRINT_LIFECYCLE.md)

## Project Status

Aryntra OS is an experimental research and engineering project. Its architecture and implementation will evolve through documented, verifiable development milestones.

## Building Aryntra OS

Aryntra OS uses a cross-platform Python build engine orchestrating LLVM (`clang++`, `ld.lld`), Rust (`x86_64-unknown-none`), and NASM:

```powershell
# Build all freestanding targets and link prototype artifact
python tools/build.py --target all

# Build individual targets
python tools/build.py --target asm
python tools/build.py --target cpp
python tools/build.py --target rust
python tools/build.py --target link

# Verify artifact integrity
python tools/build.py --target verify

# Clean build artifacts
python tools/build.py --target clean
```