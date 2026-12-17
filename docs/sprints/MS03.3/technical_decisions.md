# MS-03.3 Technical Decisions Register

**Milestone:** MS-03.3 — Task & Thread Foundation  
**Status:** RATIFIED  
**Date:** 2026-12-17  

---

## TD-01: Separation of `ThreadContext` from `ExceptionFrame`
* **Context:** The kernel already possesses a 176-byte packed `ExceptionFrame` ABI pushed by hardware interrupt/exception stubs and consumed by `exception_dispatcher` / `irq_dispatcher`.
* **Decision:** Create a distinct 160-byte, 16-byte aligned `ThreadContext` structure in `kernel/include/arch/x86_64/thread_context.hpp` rather than modifying or reusing `ExceptionFrame`.
* **Rationale:** Preserves the frozen exception ABI while providing a dedicated structure adhering strictly to System V AMD64 ABI callee-saved and caller-saved register conventions for execution management.

## TD-02: Heap-Backed Dynamic Kernel Stacks with 16 KiB Default Sizing
* **Context:** Threads require owned execution stacks. The kernel heap provides `kmalloc_aligned` with power-of-two alignment.
* **Decision:** Allocate kernel stacks dynamically via `memory::kmalloc_aligned(size, 4096)` with a default size of 16 KiB (4 pages), matching the double-fault IST stack precedent (`g_double_fault_stack`). Stack top is calculated as `base + size`, and initial `RSP` is pre-seeded at `top - 16` (16-byte aligned).
* **Rationale:** Provides ample stack headroom for C++ nested calls and ensures strict 16-byte System V AMD64 alignment.

## TD-03: Transactional Execution Descriptor Rollback on Creation Failure
* **Context:** Creating a thread involves multiple dependent steps: task validation, registry slot reservation, dynamic stack heap allocation, and task-child linkage.
* **Decision:** Enforce transactional creation semantics in `ExecutionRegistry::create_thread()`. If any step fails (e.g., heap exhaustion or task child capacity reached), all allocated resources are freed immediately via `KernelHeap::deallocate()` and descriptor slots are cleared.
* **Rationale:** Prevents orphan heap allocations and partially initialized execution descriptors.

## TD-04: Fixed-Capacity Bounded Execution Registry
* **Context:** The kernel requires a registry to track active execution descriptors without dynamic container overhead.
* **Decision:** Implement `ExecutionRegistry` as a singleton managing fixed-capacity descriptor tables (`MAX_REGISTRY_TASKS = 32`, `MAX_REGISTRY_THREADS = 64`).
* **Rationale:** Guarantees deterministic, fragmentation-free memory behavior, aligns with single-core early kernel invariants, and avoids dynamic container allocations.

## TD-05: Deferral of Guard Page Virtual Memory Mappings
* **Context:** The sprint brief requested investigating guard pages around kernel stacks.
* **Decision:** Defer stack guard page mapping to a future memory protection sprint.
* **Rationale:** Heap stacks reside within contiguous 2 MiB heap regions. Unmapping an interior page would corrupt allocator region assumptions and require intermediate page table reclamation (DEBT-02).
