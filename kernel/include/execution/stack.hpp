// Aryntra OS - Kernel Execution Stack Interface (MS-03.3 / MS-03.4 / ADR-0005)
#ifndef ARYNTRA_KERNEL_EXECUTION_STACK_HPP
#define ARYNTRA_KERNEL_EXECUTION_STACK_HPP

#include <stdint.h>
#include <stddef.h>
#include "../memory/memory_types.hpp"

namespace aryntra::execution {

// Canonical virtual address space reservation for kernel stacks (PML4 Index 352)
constexpr uint64_t STACK_VIRTUAL_BASE         = 0xFFFFB00000000000ULL;
constexpr size_t   STACK_SLOT_SIZE            = 65536; // 64 KiB per slot (16 pages)
constexpr size_t   MAX_STACK_SLOTS            = 64;    // Bounded to MAX_REGISTRY_THREADS
constexpr size_t   DEFAULT_KERNEL_STACK_SIZE  = 16384; // 16 KiB usable capacity (4 pages)
constexpr size_t   MINIMUM_KERNEL_STACK_SIZE  = 4096;  // 4 KiB usable capacity (1 page)
constexpr size_t   MAXIMUM_KERNEL_STACK_SIZE  = STACK_SLOT_SIZE - memory::PAGE_SIZE; // 60 KiB (15 pages)
constexpr size_t   MAX_STACK_PAGES            = MAXIMUM_KERNEL_STACK_SIZE / memory::PAGE_SIZE; // 15
constexpr uint32_t INVALID_STACK_SLOT         = 0xFFFFFFFFU;

struct KernelStack {
    void*    base{nullptr};                  // Lowest virtual address of usable stack buffer
    size_t   size{0};                        // Usable byte capacity
    void*    top{nullptr};                   // Highest virtual address (base + size), initial stack growth origin
    void*    guard_page{nullptr};            // Lowest virtual address of 4 KiB unmapped guard page below base
    uint32_t slot_index{INVALID_STACK_SLOT}; // Reserved slot index [0..MAX_STACK_SLOTS - 1]
    bool     owned{false};                   // Explicit dynamic ownership flag

    // Explicit physical frame ledger ensuring verifiable physical ownership and zero leaks
    uint64_t frames[MAX_STACK_PAGES]{0};
    size_t   frame_count{0};

    bool is_valid() const {
        if (base == nullptr || top == nullptr || guard_page == nullptr || !owned) {
            return false;
        }
        if (slot_index >= MAX_STACK_SLOTS) {
            return false;
        }
        if (size < MINIMUM_KERNEL_STACK_SIZE || size > MAXIMUM_KERNEL_STACK_SIZE) {
            return false;
        }

        auto base_addr  = reinterpret_cast<uintptr_t>(base);
        auto top_addr   = reinterpret_cast<uintptr_t>(top);
        auto guard_addr = reinterpret_cast<uintptr_t>(guard_page);

        // Top must equal base + size
        if (top_addr != base_addr + size) {
            return false;
        }

        // Base must be exactly one 4 KiB page above the guard page
        if (base_addr != guard_addr + memory::PAGE_SIZE) {
            return false;
        }

        // Base must be page-aligned (4 KiB); top must be 16-byte aligned for SysV ABI
        if ((base_addr & memory::PAGE_MASK) != 0 || (top_addr & 0xF) != 0) {
            return false;
        }

        // Frame ledger count must match usable page count
        size_t expected_pages = size / memory::PAGE_SIZE;
        if (frame_count != expected_pages || frame_count == 0 || frame_count > MAX_STACK_PAGES) {
            return false;
        }

        for (size_t i = 0; i < frame_count; ++i) {
            if (frames[i] == 0 || (frames[i] & memory::PAGE_MASK) != 0) {
                return false;
            }
        }

        return true;
    }

    void reset() {
        base        = nullptr;
        size        = 0;
        top         = nullptr;
        guard_page  = nullptr;
        slot_index  = INVALID_STACK_SLOT;
        owned       = false;
        frame_count = 0;
        for (size_t i = 0; i < MAX_STACK_PAGES; ++i) {
            frames[i] = 0;
        }
    }
};

// Guard-page-aware stack allocation, deallocation, and inspection operations
bool allocate_kernel_stack(KernelStack& out_stack, size_t size_bytes = DEFAULT_KERNEL_STACK_SIZE);
bool free_kernel_stack(KernelStack& stack);
bool validate_kernel_stack(const KernelStack& stack);

// Registry linkage & zero-allocation exception triage interface
bool register_stack_thread_owner(uint32_t slot_index, uint64_t thread_id);
bool check_stack_guard_violation(uint64_t fault_address, uint64_t& out_thread_id, uint32_t& out_slot);

} // namespace aryntra::execution

#endif // ARYNTRA_KERNEL_EXECUTION_STACK_HPP
