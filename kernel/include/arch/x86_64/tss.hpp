// Aryntra OS - Task State Segment (TSS) Interface (MS-02.4)

#ifndef ARYNTRA_KERNEL_ARCH_X86_64_TSS_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_TSS_HPP

#include <stdint.h>
#include <stddef.h>

namespace aryntra::arch::x86_64 {

// Standard 64-bit x86-64 Task State Segment structure (104 bytes)
struct [[gnu::packed]] TSS {
    uint32_t reserved0{0};
    uint64_t rsp0{0};
    uint64_t rsp1{0};
    uint64_t rsp2{0};
    uint64_t reserved1{0};
    uint64_t ist[7]{0, 0, 0, 0, 0, 0, 0}; // ist[0] = IST1, ..., ist[6] = IST7
    uint64_t reserved2{0};
    uint16_t reserved3{0};
    uint16_t iomap_base{sizeof(TSS)}; // Offset to I/O bitmap (set to 104 to disable)
};
static_assert(sizeof(TSS) == 104, "64-bit TSS structure must be exactly 104 bytes");

class TSSManager {
public:
    static TSSManager& instance();

    void initialize();
    void load();

    uint64_t get_tss_address() const { return reinterpret_cast<uint64_t>(&m_tss); }
    uint32_t get_tss_size() const { return sizeof(TSS); }
    uint64_t get_double_fault_stack_top() const;

    bool is_initialized() const { return m_initialized; }

private:
    TSSManager() = default;

    TSS m_tss{};
    bool m_initialized{false};
};

} // namespace aryntra::arch::x86_64

#endif // ARYNTRA_KERNEL_ARCH_X86_64_TSS_HPP
