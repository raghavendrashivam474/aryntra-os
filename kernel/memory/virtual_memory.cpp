// Aryntra OS - Virtual Memory Manager Implementation (MS-02.3)

#include "../include/memory/virtual_memory.hpp"
#include "../include/serial.hpp"

namespace aryntra::memory {

VirtualMemoryManager& VirtualMemoryManager::instance() {
    static VirtualMemoryManager s_instance;
    return s_instance;
}

uint64_t VirtualMemoryManager::get_active_cr3() const {
    uint64_t cr3_val;
    asm volatile("mov %%cr3, %0" : "=r"(cr3_val));
    return cr3_val;
}

uint64_t* VirtualMemoryManager::get_table_ptr(uint64_t phys_addr) const {
    if (m_pmm == nullptr) return nullptr;
    return static_cast<uint64_t*>(m_pmm->phys_to_virt(phys_addr & ~PAGE_MASK));
}

bool VirtualMemoryManager::initialize(PhysicalMemoryManager& pmm) {
    m_pmm = &pmm;
    m_pml4_phys = get_active_cr3() & ~0xFFFULL;

    if (m_pml4_phys == 0) {
        return false;
    }

    m_pml4_virt = get_table_ptr(m_pml4_phys);
    if (m_pml4_virt == nullptr) {
        return false;
    }

    m_initialized = true;
    return true;
}

bool VirtualMemoryManager::translate(uint64_t virtual_address, uint64_t& physical_address) const {
    if (!m_initialized || !is_canonical(virtual_address)) {
        return false;
    }

    uint64_t pml4_i = pml4_index(virtual_address);
    uint64_t pml4e = m_pml4_virt[pml4_i];
    if (!(pml4e & PageFlags::PRESENT)) {
        return false;
    }

    uint64_t* pdpt = get_table_ptr(pml4e);
    if (pdpt == nullptr) return false;
    uint64_t pdpt_i = pdpt_index(virtual_address);
    uint64_t pdpte = pdpt[pdpt_i];
    if (!(pdpte & PageFlags::PRESENT)) {
        return false;
    }
    // 1 GiB huge page check
    if (pdpte & PageFlags::HUGE_PAGE) {
        physical_address = (pdpte & ~0x3FFFFFFFULL) + (virtual_address & 0x3FFFFFFFULL);
        return true;
    }

    uint64_t* pd = get_table_ptr(pdpte);
    if (pd == nullptr) return false;
    uint64_t pd_i = pd_index(virtual_address);
    uint64_t pde = pd[pd_i];
    if (!(pde & PageFlags::PRESENT)) {
        return false;
    }
    // 2 MiB huge page check
    if (pde & PageFlags::HUGE_PAGE) {
        physical_address = (pde & ~0x1FFFFFULL) + (virtual_address & 0x1FFFFFULL);
        return true;
    }

    uint64_t* pt = get_table_ptr(pde);
    if (pt == nullptr) return false;
    uint64_t pt_i = pt_index(virtual_address);
    uint64_t pte = pt[pt_i];
    if (!(pte & PageFlags::PRESENT)) {
        return false;
    }

    physical_address = (pte & ~PAGE_MASK) + (virtual_address & PAGE_MASK);
    return true;
}

bool VirtualMemoryManager::map_page(uint64_t virtual_address, uint64_t physical_address, uint64_t flags) {
    if (!m_initialized || !is_canonical(virtual_address) || !is_aligned(virtual_address) || !is_aligned(physical_address)) {
        return false;
    }

    // Level 4: PML4
    uint64_t pml4_i = pml4_index(virtual_address);
    uint64_t pml4e = m_pml4_virt[pml4_i];
    uint64_t* pdpt = nullptr;

    if (!(pml4e & PageFlags::PRESENT)) {
        uint64_t new_table_phys = 0;
        if (!m_pmm->allocate_frame(new_table_phys)) return false;

        pdpt = get_table_ptr(new_table_phys);
        for (size_t i = 0; i < 512; ++i) pdpt[i] = 0;

        m_pml4_virt[pml4_i] = new_table_phys | PageFlags::PRESENT | PageFlags::WRITABLE | (flags & PageFlags::USER);
    } else {
        pdpt = get_table_ptr(pml4e);
        if (pdpt == nullptr) return false;
    }

    // Level 3: PDPT
    uint64_t pdpt_i = pdpt_index(virtual_address);
    uint64_t pdpte = pdpt[pdpt_i];
    uint64_t* pd = nullptr;

    if (!(pdpte & PageFlags::PRESENT)) {
        uint64_t new_table_phys = 0;
        if (!m_pmm->allocate_frame(new_table_phys)) return false;

        pd = get_table_ptr(new_table_phys);
        for (size_t i = 0; i < 512; ++i) pd[i] = 0;

        pdpt[pdpt_i] = new_table_phys | PageFlags::PRESENT | PageFlags::WRITABLE | (flags & PageFlags::USER);
    } else {
        if (pdpte & PageFlags::HUGE_PAGE) return false; // Collision with 1 GiB page
        pd = get_table_ptr(pdpte);
        if (pd == nullptr) return false;
    }

    // Level 2: PD
    uint64_t pd_i = pd_index(virtual_address);
    uint64_t pde = pd[pd_i];
    uint64_t* pt = nullptr;

    if (!(pde & PageFlags::PRESENT)) {
        uint64_t new_table_phys = 0;
        if (!m_pmm->allocate_frame(new_table_phys)) return false;

        pt = get_table_ptr(new_table_phys);
        for (size_t i = 0; i < 512; ++i) pt[i] = 0;

        pd[pd_i] = new_table_phys | PageFlags::PRESENT | PageFlags::WRITABLE | (flags & PageFlags::USER);
    } else {
        if (pde & PageFlags::HUGE_PAGE) return false; // Collision with 2 MiB page
        pt = get_table_ptr(pde);
        if (pt == nullptr) return false;
    }

    // Level 1: PT
    uint64_t pt_i = pt_index(virtual_address);
    if (pt[pt_i] & PageFlags::PRESENT) {
        // Mapping already exists - do not overwrite silently
        return false;
    }

    pt[pt_i] = (physical_address & ~PAGE_MASK) | flags | PageFlags::PRESENT;
    invlpg(virtual_address);
    return true;
}

bool VirtualMemoryManager::unmap_page(uint64_t virtual_address) {
    if (!m_initialized || !is_canonical(virtual_address) || !is_aligned(virtual_address)) {
        return false;
    }

    uint64_t pml4_i = pml4_index(virtual_address);
    uint64_t pml4e = m_pml4_virt[pml4_i];
    if (!(pml4e & PageFlags::PRESENT)) return false;

    uint64_t* pdpt = get_table_ptr(pml4e);
    if (pdpt == nullptr) return false;
    uint64_t pdpt_i = pdpt_index(virtual_address);
    uint64_t pdpte = pdpt[pdpt_i];
    if (!(pdpte & PageFlags::PRESENT) || (pdpte & PageFlags::HUGE_PAGE)) return false;

    uint64_t* pd = get_table_ptr(pdpte);
    if (pd == nullptr) return false;
    uint64_t pd_i = pd_index(virtual_address);
    uint64_t pde = pd[pd_i];
    if (!(pde & PageFlags::PRESENT) || (pde & PageFlags::HUGE_PAGE)) return false;

    uint64_t* pt = get_table_ptr(pde);
    if (pt == nullptr) return false;
    uint64_t pt_i = pt_index(virtual_address);
    if (!(pt[pt_i] & PageFlags::PRESENT)) return false;

    pt[pt_i] = 0;
    invlpg(virtual_address);
    return true;
}

bool VirtualMemoryManager::run_self_test() {
    if (!m_initialized) return false;

    // Allocate a fresh frame from PMM
    uint64_t test_phys = 0;
    if (!m_pmm->allocate_frame(test_phys)) return false;

    // Use a dedicated higher-half test address unlikely to collide (e.g. 0xFFFF900000000000)
    uint64_t test_vaddr = 0xFFFF900000000000ULL;

    // Ensure it is not currently mapped
    uint64_t existing_phys = 0;
    if (translate(test_vaddr, existing_phys)) {
        m_pmm->release_frame(test_phys);
        return false;
    }

    // Map test page as PRESENT | WRITABLE
    if (!map_page(test_vaddr, test_phys, PageFlags::WRITABLE)) {
        m_pmm->release_frame(test_phys);
        return false;
    }

    // Verify virtual translation matches physical frame
    uint64_t translated_phys = 0;
    if (!translate(test_vaddr, translated_phys) || translated_phys != test_phys) {
        unmap_page(test_vaddr);
        m_pmm->release_frame(test_phys);
        return false;
    }

    // Read/Write test: write pattern via virtual pointer and verify
    volatile uint64_t* ptr = reinterpret_cast<volatile uint64_t*>(test_vaddr);
    *ptr = 0x55AA55AA12345678ULL;
    if (*ptr != 0x55AA55AA12345678ULL) {
        unmap_page(test_vaddr);
        m_pmm->release_frame(test_phys);
        return false;
    }

    // Unmap the test page
    if (!unmap_page(test_vaddr)) {
        m_pmm->release_frame(test_phys);
        return false;
    }

    // Verify translation now fails after unmap
    if (translate(test_vaddr, translated_phys)) {
        m_pmm->release_frame(test_phys);
        return false;
    }

    // Free the test physical frame
    if (!m_pmm->release_frame(test_phys)) {
        return false;
    }

    return true;
}

} // namespace aryntra::memory