// Aryntra OS - Kernel Execution Stack Interface (MS-03.3)
#ifndef ARYNTRA_KERNEL_EXECUTION_STACK_HPP
#define ARYNTRA_KERNEL_EXECUTION_STACK_HPP

#include <stdint.h>
#include <stddef.h>

namespace aryntra::execution {

constexpr size_t DEFAULT_KERNEL_STACK_SIZE = 16384; // 16 KiB (4 pages), matching double-fault stack precedent
constexpr size_t MINIMUM_KERNEL_STACK_SIZE = 4096;  // 4 KiB (1 page)
constexpr size_t KERNEL_STACK_ALIGNMENT    = 4096;  // 4 KiB base alignment

struct KernelStack {
    void*  base{nullptr}; // Lowest virtual address of allocated buffer
    size_t size{0};       // Total byte capacity
    void*  top{nullptr};  // Highest virtual address (base + size), initial stack growth origin
    bool   owned{false};  // Explicit dynamic ownership flag

    bool is_valid() const {
        if (base == nullptr || top == nullptr || size < MINIMUM_KERNEL_STACK_SIZE || !owned) {
            return false;
        }
        auto base_addr = reinterpret_cast<uintptr_t>(base);
        auto top_addr  = reinterpret_cast<uintptr_t>(top);
        if (top_addr != base_addr + size) {
            return false;
        }
        // Base must be at least 16-byte aligned; top must be 16-byte aligned for SysV ABI
        if ((base_addr & 0xF) != 0 || (top_addr & 0xF) != 0) {
            return false;
        }
        return true;
    }

    void reset() {
        base  = nullptr;
        size  = 0;
        top   = nullptr;
        owned = false;
    }
};

// Stack allocation and deallocation operations using KernelHeap
bool allocate_kernel_stack(KernelStack& out_stack, size_t size_bytes = DEFAULT_KERNEL_STACK_SIZE);
bool free_kernel_stack(KernelStack& stack);
bool validate_kernel_stack(const KernelStack& stack);

} // namespace aryntra::execution

#endif // ARYNTRA_KERNEL_EXECUTION_STACK_HPP
