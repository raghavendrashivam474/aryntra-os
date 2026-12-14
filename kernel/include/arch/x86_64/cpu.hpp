// Aryntra OS - Low-Level x86-64 CPU Primitives & Control Instructions (MS-03.1)
#ifndef ARYNTRA_KERNEL_ARCH_X86_64_CPU_HPP
#define ARYNTRA_KERNEL_ARCH_X86_64_CPU_HPP

#include <stdint.h>

namespace aryntra::arch::x86_64::cpu {

// --- Port I/O Primitives ---

inline void outb(uint16_t port, uint8_t val) {
    asm volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    asm volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

inline void outw(uint16_t port, uint16_t val) {
    asm volatile("outw %0, %1" : : "a"(val), "Nd"(port));
}

inline uint16_t inw(uint16_t port) {
    uint16_t ret;
    asm volatile("inw %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

inline void outl(uint16_t port, uint32_t val) {
    asm volatile("outl %0, %1" : : "a"(val), "Nd"(port));
}

inline uint32_t inl(uint16_t port) {
    uint32_t ret;
    asm volatile("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

inline void io_wait() {
    // Port 0x80 is historically unused and safe for a ~1 microsecond I/O delay
    outb(0x80, 0x00);
}

// --- Model Specific Register (MSR) Primitives ---

inline uint64_t rdmsr(uint32_t msr) {
    uint32_t low = 0;
    uint32_t high = 0;
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));
    return (static_cast<uint64_t>(high) << 32) | static_cast<uint64_t>(low);
}

inline void wrmsr(uint32_t msr, uint64_t value) {
    uint32_t low = static_cast<uint32_t>(value & 0xFFFFFFFF);
    uint32_t high = static_cast<uint32_t>((value >> 32) & 0xFFFFFFFF);
    asm volatile("wrmsr" : : "a"(low), "d"(high), "c"(msr));
}

// --- CPUID Primitive ---

inline void cpuid(uint32_t leaf, uint32_t subleaf, uint32_t& eax, uint32_t& ebx, uint32_t& ecx, uint32_t& edx) {
    asm volatile("cpuid"
                 : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                 : "a"(leaf), "c"(subleaf));
}

// --- Processor State & Interrupt Control Primitives ---

inline void cli() {
    asm volatile("cli" : : : "memory");
}

inline void sti() {
    asm volatile("sti" : : : "memory");
}

inline void hlt() {
    asm volatile("hlt" : : : "memory");
}

inline void pause() {
    asm volatile("pause" : : : "memory");
}

inline uint64_t read_rflags() {
    uint64_t rflags;
    asm volatile("pushfq; popq %0" : "=r"(rflags) : : "memory");
    return rflags;
}

inline bool are_interrupts_enabled() {
    return (read_rflags() & (1ULL << 9)) != 0; // Bit 9 = IF (Interrupt Flag)
}

} // namespace aryntra::arch::x86_64::cpu

#endif // ARYNTRA_KERNEL_ARCH_X86_64_CPU_HPP
