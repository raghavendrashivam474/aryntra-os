# Development Workflow

This document defines the mandatory end-to-end engineering workflow for all changes made to Aryntra OS.

## 1. Standard Development Lifecycle

All contributions follow a linear, verifiable progression from task definition to `main` integration:

```text
Issue / Approved Task
        |
        v
Feature Branch
        |
        v
Implementation
        |
        v
Local Verification
        |
        v
Pull Request
        |
        v
Automated Checks
        |
        v
Review
        |
        v
Merge into main

```

### Step-by-Step Procedure

1. **Verify Baseline State**:
Ensure your local working tree is clean and synchronized with `origin/main`:
```powershell
git status
git switch main
git pull --ff-only origin main

```


2. **Create a Feature Branch**:
Branch from `main` using the standard naming convention:
```powershell
git switch -c <type>/<short-description>

```


3. **Implement in Atomic Units**:
Keep changes focused on the approved task scope. Avoid bundling unrelated refactors, unapproved architectural changes, or speculative code.
4. **Perform Local Verification**:
Inspect diffs, validate formatting, and execute all applicable verification scripts:
```powershell
git status
git diff
git diff --check

```


5. **Commit Changes**:
Stage intended files explicitly and write clear, conventional commit messages.
6. **Open a Pull Request**:
Push the feature branch to `origin` and open a PR targeting `main`. Complete every section of the PR template truthfully.
7. **Automated Checks and Review**:
Wait for GitHub Actions repository and build checks to complete. Investigate any failure or review finding thoroughly before updating the branch.
8. **Merge and Clean Up**:
Once checks pass and maintainer review is complete, merge the PR into `main` and synchronize your local repository.

## 2. Branch Naming Convention

Branch names must be lowercase, hyphen-separated, and prefixed with the change category:

| Prefix | Purpose | Example |
| --- | --- | --- |
| `feat/` | New feature or subsystem within sprint scope | `feat/kernel-entry`, `feat/capability-registry` |
| `fix/` | Defect repair or configuration fix | `fix/build-configuration` |
| `docs/` | Architecture, governance, or ADR documentation | `docs/architecture-overview` |
| `chore/` | Repository housekeeping, CI setup, or tooling | `chore/ci-foundation`, `chore/m00-repository-governance` |
| `test/` | Verification harnesses and test suites | `test/memory-allocator-bounds` |

## 3. Commit Message Convention

All commits must follow the format:

```text
type: short description

```

### Guidelines

* Use the imperative mood (`add`, `fix`, `document`, `configure` — not `added` or `adds`).
* Keep the summary line concise (under 72 characters).
* Separate logical workstreams into distinct commits rather than one monolithic commit.

### Standard Examples

```text
feat: add kernel entry point
fix: correct boot information parsing
docs: document capability contracts
chore: configure repository checks
test: add memory manager tests

```

## 4. Prohibited Git Operations on `main`

To protect repository history and traceability, never run destructive history-rewriting commands against the shared `main` branch:

* `git reset --hard` (when discarding published commits)
* `git push --force`
* `git push --force-with-lease`
* `git rebase` (on commits already merged to `main`)
* `git commit --amend` (on `main`)
* `git filter-branch`

The initial foundation commit (`1178369`) and all subsequent milestone history must remain intact.

```