// Aryntra OS - Kernel Execution Stack Implementation (MS-03.3 / MS-03.4 / ADR-0005)
#include "../include/execution/stack.hpp"
#include "../include/memory/physical_memory.hpp"
#include "../include/memory/virtual_memory.hpp"

namespace aryntra::execution {

namespace {

struct StackSlotMetadata {
    bool     in_use{false};
    uint64_t thread_id{0};
};

StackSlotMetadata s_slots[MAX_STACK_SLOTS]{};

int32_t acquire_free_slot() {
    for (size_t i = 0; i < MAX_STACK_SLOTS; ++i) {
        if (!s_slots[i].in_use) {
            s_slots[i].in_use = true;
            s_slots[i].thread_id = 0;
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void release_slot(uint32_t slot) {
    if (slot < MAX_STACK_SLOTS) {
        s_slots[slot].in_use = false;
        s_slots[slot].thread_id = 0;
    }
}

} // namespace

bool allocate_kernel_stack(KernelStack& out_stack, size_t size_bytes) {
    out_stack.reset();

    if (size_bytes < MINIMUM_KERNEL_STACK_SIZE) {
        size_bytes = MINIMUM_KERNEL_STACK_SIZE;
    }
    if (size_bytes > MAXIMUM_KERNEL_STACK_SIZE) {
        size_bytes = MAXIMUM_KERNEL_STACK_SIZE;
    }

    // Align usable stack size to 4 KiB page boundary (and thus to 16 bytes for ABI)
    size_bytes = memory::align_up(size_bytes, memory::PAGE_SIZE);
    size_t page_count = size_bytes / memory::PAGE_SIZE;

    if (page_count == 0 || page_count > MAX_STACK_PAGES) {
        return false;
    }

    int32_t slot = acquire_free_slot();
    if (slot < 0) {
        return false; // Virtual stack slot capacity reached
    }

    uint64_t slot_base   = STACK_VIRTUAL_BASE + (static_cast<uint64_t>(slot) * STACK_SLOT_SIZE);
    uint64_t guard_vaddr = slot_base;
    uint64_t usable_base = slot_base + memory::PAGE_SIZE;
    uint64_t usable_top  = usable_base + size_bytes;

    auto& pmm = memory::PhysicalMemoryManager::instance();
    auto& vmm = memory::VirtualMemoryManager::instance();

    if (!pmm.is_initialized() || !vmm.is_initialized()) {
        release_slot(static_cast<uint32_t>(slot));
        return false;
    }

    // Guard page remains intentionally unmapped (PTE = 0)
    // Map usable stack pages [usable_base, usable_top)
    bool mapping_failed = false;
    size_t mapped_count = 0;

    for (size_t i = 0; i < page_count; ++i) {
        uint64_t page_vaddr = usable_base + (i * memory::PAGE_SIZE);
        uint64_t phys_frame = 0;

        if (!pmm.allocate_frame(phys_frame)) {
            mapping_failed = true;
            break;
        }

        if (!vmm.map_page(page_vaddr, phys_frame, memory::PageFlags::WRITABLE)) {
            pmm.release_frame(phys_frame);
            mapping_failed = true;
            break;
        }

        out_stack.frames[i] = phys_frame;
        mapped_count++;
    }

    // Transactional Rollback on partial failure
    if (mapping_failed) {
        for (size_t i = mapped_count; i > 0; --i) {
            size_t idx = i - 1;
            uint64_t page_vaddr = usable_base + (idx * memory::PAGE_SIZE);
            uint64_t phys_frame = out_stack.frames[idx];

            vmm.unmap_page(page_vaddr);
            pmm.release_frame(phys_frame);
            out_stack.frames[idx] = 0;
        }

        release_slot(static_cast<uint32_t>(slot));
        out_stack.reset();
        return false;
    }

    out_stack.base        = reinterpret_cast<void*>(usable_base);
    out_stack.size        = size_bytes;
    out_stack.top         = reinterpret_cast<void*>(usable_top);
    out_stack.guard_page  = reinterpret_cast<void*>(guard_vaddr);
    out_stack.slot_index  = static_cast<uint32_t>(slot);
    out_stack.frame_count = mapped_count;
    out_stack.owned       = true;

    if (!validate_kernel_stack(out_stack)) {
        free_kernel_stack(out_stack);
        return false;
    }

    return true;
}

bool free_kernel_stack(KernelStack& stack) {
    if (!stack.owned || stack.base == nullptr || stack.slot_index >= MAX_STACK_SLOTS) {
        return false;
    }

    auto& pmm = memory::PhysicalMemoryManager::instance();
    auto& vmm = memory::VirtualMemoryManager::instance();

    uint64_t usable_base = reinterpret_cast<uint64_t>(stack.base);
    size_t count = stack.frame_count;

    // Unmap virtual pages and return physical frames to PMM
    for (size_t i = 0; i < count; ++i) {
        uint64_t page_vaddr = usable_base + (i * memory::PAGE_SIZE);
        uint64_t phys_frame = stack.frames[i];

        if (phys_frame != 0) {
            vmm.unmap_page(page_vaddr);
            pmm.release_frame(phys_frame);
        }
    }

    release_slot(stack.slot_index);
    stack.reset();

    return true;
}

bool validate_kernel_stack(const KernelStack& stack) {
    return stack.is_valid();
}

bool register_stack_thread_owner(uint32_t slot_index, uint64_t thread_id) {
    if (slot_index >= MAX_STACK_SLOTS) {
        return false;
    }
    s_slots[slot_index].thread_id = thread_id;
    return true;
}

bool check_stack_guard_violation(uint64_t fault_address, uint64_t& out_thread_id, uint32_t& out_slot) {
    constexpr uint64_t STACK_WINDOW_END = STACK_VIRTUAL_BASE + (MAX_STACK_SLOTS * STACK_SLOT_SIZE);

    if (fault_address < STACK_VIRTUAL_BASE || fault_address >= STACK_WINDOW_END) {
        return false;
    }

    uint64_t offset_in_window = fault_address - STACK_VIRTUAL_BASE;
    uint32_t slot = static_cast<uint32_t>(offset_in_window / STACK_SLOT_SIZE);
    uint64_t offset_in_slot   = offset_in_window % STACK_SLOT_SIZE;

    // Guard page occupies [offset 0, offset 4096) within each slot
    if (offset_in_slot < memory::PAGE_SIZE) {
        out_slot      = slot;
        out_thread_id = (slot < MAX_STACK_SLOTS) ? s_slots[slot].thread_id : 0;
        return true;
    }

    return false;
}

} // namespace aryntra::execution
