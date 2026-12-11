# Sprint Lifecycle

Aryntra OS uses an objective-driven, flexible sprint lifecycle rather than rigid calendar timeboxes. A sprint lasts as long as needed to design, implement, and verify a coherent engineering milestone safely.

## 1. Flexible Sprint Model

- There is no mandatory one-week or two-week duration.
- Sprints are organized sequentially as milestones (e.g., `M-00`, `M-01`, `M-02`).
- A new sprint does not start until the preceding sprint has passed verification, merged to `main`, and been closed with an annotated tag.

## 2. Mandatory Sprint Specification

Every sprint must define the following ten elements before implementation begins:

1. **Sprint Identifier**: Unique milestone code and title (e.g., `M-00 — Repository & Engineering Governance`).
2. **Objective**: The concrete engineering outcome the sprint must achieve.
3. **Scope**: Numbered workstreams (`MXX-W01`, `MXX-W02`, etc.) specifying exact deliverables.
4. **Exclusions**: Items explicitly out of scope to prevent premature implementation or scope creep.
5. **Technical Dependencies**: Prerequisite milestones, tools, or architectural decisions required.
6. **Acceptance Criteria**: Concrete, binary checklist items across integrity, implementation, testing, and governance.
7. **Verification Strategy**: Exact commands, automated workflows, or runtime tests used to prove each acceptance criterion.
8. **Documentation Requirements**: Architecture, governance, or user/developer docs that must be created or updated.
9. **Showcase or Demonstration**: Reproducible procedure demonstrating the completed sprint output on a clean environment.
10. **Closure Report**: Summary of completed work, verification outputs, known limitations, and architectural state at sprint end.

## 3. Sprint Execution Phases

```text
1. Sprint Definition & Scope Lock
        |
        v
2. Baseline Audit & Feature Branch Setup
        |
        v
3. Incremental Workstream Implementation (Atomic Commits)
        |
        v
4. Local & Automated CI Verification
        |
        v
5. Pull Request Review & Merge to main
        |
        v
6. Closure Report & Annotated Tag (v-M-XX)

```

## 4. Sprint Closure Standard

A sprint is officially closed only when all of the following conditions are verified:

* Every approved workstream in the sprint scope is complete.
* Every acceptance criterion has been executed and verified.
* Known limitations and deferred items are explicitly recorded.
* All changes are merged into `main` via Pull Request with passing CI checks.
* The local and remote `main` branches are synchronized and the working tree is clean.
* An annotated Git tag following the format `v-M-XX` (for example, `v-M-00`) is created on the merge commit and pushed to `origin`.

```