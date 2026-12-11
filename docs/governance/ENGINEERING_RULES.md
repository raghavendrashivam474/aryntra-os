# Engineering Rules

Aryntra OS is governed by explicit engineering rules designed to prevent scope creep, undocumented architectural drift, and fragile builds. All contributors and maintainers must adhere to these rules.

## 1. Core Sprint and Governance Rules

- **No sprint without defined acceptance criteria.**
  Work may not begin on a milestone or sprint until its objective, scope, exclusions, and verifiable acceptance criteria are documented.
- **No sprint closure without verification.**
  Every acceptance criterion must be backed by executed verification steps—never assumed complete because files exist.
- **No undocumented architectural dependencies.**
  Cross-component dependencies and capability interfaces must be documented before or alongside implementation.
- **No substantive direct commits to `main`.**
  All engineering, documentation, and workflow changes must enter `main` through a verified Pull Request.
- **No unapproved sprint scope expansion.**
  Do not implement components belonging to future milestones during an active sprint. New ideas must be logged or proposed separately.
- **Every completed sprint must have a reproducible demonstration.**
  Each sprint must define and execute a concrete verification procedure or showcase proving the milestone objective is met.
- **Every completed sprint receives an annotated Git tag.**
  Upon verified sprint closure on `main`, an annotated tag (e.g., `v-M-00`) must be created and pushed.
- **Required automated checks must pass before merging.**
  Pull requests may not be merged while required CI checks are failing.
- **Automated review findings must be investigated, not blindly accepted.**
  Evaluate static analysis, CI, or automated review warnings against Aryntra OS architectural context before applying fixes.
- **Build artifacts remain outside source control unless explicitly released.**
  Object files, binaries, disk images, logs, and temporary outputs must remain ignored via `.gitignore`.

## 2. Repository Hygiene and Code Discipline

- **Avoid unnecessary dependencies**: Every external tool, library, or GitHub Action increases maintenance and supply-chain surface area. Introduce dependencies only with clear justification.
- **Do not commit secrets**: Credentials, keys, local paths containing sensitive tokens, and `.env` files must never enter Git history.
- **Preserve module boundaries**: Respect the separation between `boot/`, `kernel/`, `runtime/`, `interfaces/`, `capabilities/`, `environments/`, and `shell/`.
- **Avoid unreviewed breaking changes**: Modifications to established contracts or directory structures require prior architectural approval.
- **Keep generated files out of source control**: Never commit compiler outputs, IDE metadata, Python caches, or Rust `target/` directories.
- **Prefer reproducible builds and tests**: Scripts, checks, and build steps must behave deterministically across clean checkouts.

## 3. Baseline Protection Rules

- Do not delete, rename, or reorganize the established top-level monorepo directories without an approved ADR.
- Do not replace the hybrid C++ kernel / Rust systems-runtime / Assembly boot architectural baseline without formal maintainer approval.
- Do not present proposed or deferred architectural concepts as implemented features in documentation or code comments.