# Contributing to Aryntra OS

Thank you for contributing to Aryntra OS. Because Aryntra OS is an experimental, capability-oriented operating system built incrementally through deliberate engineering milestones, all contributions must follow the repository governance and architectural rules defined in this document.

## 1. Engineering Philosophy

Aryntra OS follows a strict engineering loop:

**Observe friction → Understand the problem → Design the model → Experiment → Verify → Evolve.**

- **Incremental delivery:** Do not implement speculative abstractions or unapproved subsystems.
- **Truthful documentation:** Clearly distinguish between what is `IMPLEMENTED`, `LOCKED`, `PROPOSED`, and `DEFERRED`. Never describe planned functionality as already implemented.
- **Baseline preservation:** Respect established architectural directions and repository structure unless an architectural proposal has been formally approved.

## 2. Repository Organization

Aryntra OS uses a single monorepo layout. Do not rename, merge, delete, or reorganize top-level directories without an approved Architecture Decision Record (ADR).

| Directory | Responsibility |
|---|---|
| `boot/` | Boot infrastructure (BIOS/UEFI handoff and early initialization) |
| `kernel/` | Core C++ kernel implementation |
| `runtime/` | Rust-led systems and capability runtime |
| `interfaces/` | Shared, implementation-independent capability contracts |
| `capabilities/` | Modular system capability implementations |
| `environments/` | Composable environment definitions and policies |
| `shell/` | Terminal and graphical interaction interfaces |
| `tools/` | Python and host-side engineering tools |
| `tests/` | Integration, harness, and subsystem testing infrastructure |
| `docs/` | Architecture, decision records, and governance documentation |
| `scripts/` | Build, verification, and automation scripts |
| `.github/` | GitHub Actions workflows, issue forms, and pull-request templates |

## 3. Branching Conventions

All work must occur on a dedicated feature branch created from an up-to-date `main` branch. Direct commits to `main` are prohibited.

Use the following branch naming format:

`<type>/<short-kebab-description>`

### Standard Branch Prefixes

- `feat/` — New approved capability, subsystem, or feature (e.g., `feat/kernel-entry`, `feat/capability-registry`)
- `fix/` — Bug fix or build/verification repair (e.g., `fix/build-configuration`)
- `docs/` — Documentation or ADR updates (e.g., `docs/architecture-overview`)
- `chore/` — Repository maintenance, governance, or tooling upkeep (e.g., `chore/ci-foundation`)
- `test/` — Test suite additions or verification harnesses

## 4. Commit Message Conventions

Commits must be small, atomic, and logically separated. Use the following format:

```text
type: short imperative description

```

### Allowed Commit Types

* `feat`: Introduce a new feature or component within approved sprint scope
* `fix`: Correct a defect or broken configuration
* `docs`: Create or update documentation and ADRs
* `chore`: Repository structure, governance, or non-production maintenance
* `ci`: Create or update continuous integration workflows
* `test`: Add or update verification tests

### Examples

```text
feat: add kernel entry point
fix: correct boot information parsing
docs: document capability contracts
chore: configure repository checks
test: add memory manager tests

```

## 5. Pull-Request Expectations

Every change entering `main` requires a Pull Request (PR) using `.github/PULL_REQUEST_TEMPLATE.md`:

* **Approved Scope**: Every PR must map to an approved sprint task or issue.
* **Architectural Alignment**: Any impact on interfaces, module boundaries, or technology direction must be explicitly declared.
* **Clean Diff**: Run `git diff --check` before committing. Do not include unrelated formatting changes, secrets, or build artifacts.
* **Verification Evidence**: Document the exact commands, scripts, or CI checks executed to verify the change.

## 6. Testing and Verification Expectations

* Never claim a check or test passed unless it was actually executed and verified.
* All required GitHub Actions status checks must pass before merging.
* Every sprint deliverable must be accompanied by a reproducible verification step or demonstration.

## 7. Documentation Expectations

* If a change introduces or modifies a workflow, tool, contract, or component boundary, update the corresponding documentation in the same PR.
* Keep documentation concise, accurate, and free of speculative claims.

## 8. Architectural Change Procedure

Contributors must not silently resolve open architectural questions or alter locked architectural decisions during implementation. If you identify an architectural limitation or improvement, follow this six-step procedure:

1. **Identify the problem**: Document the existing design, the observed limitation, why it matters, and which components are affected.
2. **Investigate alternatives**: Evaluate the current approach, the proposed alternative, and other viable options across compatibility, security, performance, and maintenance cost.
3. **Write a proposal**: Draft an architectural proposal or ADR using `docs/decisions/ADR_TEMPLATE.md` with status `Proposed`. Do not modify implementation code yet.
4. **Obtain maintainer approval**: Submit the proposal for maintainer review. The maintainer may accept, reject, request further investigation, or defer the proposal.
5. **Implement through a separate approved task**: Once accepted, update the architecture docs, create a dedicated implementation task, implement on a feature branch, verify, and submit a PR.
6. **Preserve decision history**: Never erase prior decisions silently. Supersede or update existing records so architectural evolution remains traceable.

## 9. Sprint Completion Requirements

A sprint is complete only when:

* All approved sprint workstreams and acceptance criteria are satisfied and verified.
* Documentation accurately reflects the current state of the repository.
* All automated checks pass and changes are merged into `main`.
* The working tree is clean and an annotated milestone tag (e.g., `v-M-00`) is created on `main`.

For complete details, see:

* [Development Workflow](https://www.google.com/search?q=docs/DEVELOPMENT_WORKFLOW.md)
* [Engineering Rules](https://www.google.com/search?q=docs/ENGINEERING_RULES.md)
* [Sprint Lifecycle](https://www.google.com/search?q=docs/SPRINT_LIFECYCLE.md)
* [Architecture Overview](https://www.google.com/search?q=docs/ARCHITECTURE_OVERVIEW.md)

```