// Aryntra OS - Kernel Execution Stack Implementation (MS-03.3)
#include "../include/execution/stack.hpp"
#include "../include/memory/kernel_heap.hpp"
#include "../include/memory/memory_types.hpp"

namespace aryntra::execution {

bool allocate_kernel_stack(KernelStack& out_stack, size_t size_bytes) {
    out_stack.reset();

    if (size_bytes < MINIMUM_KERNEL_STACK_SIZE) {
        size_bytes = MINIMUM_KERNEL_STACK_SIZE;
    }

    // Align requested stack size to 16-byte boundary
    size_bytes = (size_bytes + 0xF) & ~static_cast<size_t>(0xF);

    // Allocate stack memory from kernel heap with 4 KiB page alignment
    void* stack_buf = memory::kmalloc_aligned(size_bytes, KERNEL_STACK_ALIGNMENT);
    if (stack_buf == nullptr) {
        return false;
    }

    out_stack.base  = stack_buf;
    out_stack.size  = size_bytes;
    out_stack.top   = static_cast<void*>(static_cast<uint8_t*>(stack_buf) + size_bytes);
    out_stack.owned = true;

    if (!validate_kernel_stack(out_stack)) {
        memory::KernelHeap::instance().deallocate(stack_buf);
        out_stack.reset();
        return false;
    }

    return true;
}

bool free_kernel_stack(KernelStack& stack) {
    if (!stack.owned || stack.base == nullptr) {
        return false;
    }

    void* ptr_to_free = stack.base;
    stack.reset(); // Clear metadata first to prevent double-free via descriptor

    return memory::KernelHeap::instance().deallocate(ptr_to_free);
}

bool validate_kernel_stack(const KernelStack& stack) {
    return stack.is_valid();
}

} // namespace aryntra::execution
