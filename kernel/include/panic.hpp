// Aryntra OS - Early Kernel Failure & Controlled Halt Mechanism (MS-02.1)

#ifndef ARYNTRA_KERNEL_PANIC_HPP
#define ARYNTRA_KERNEL_PANIC_HPP

namespace aryntra::kernel {

[[noreturn]] void panic(const char* stage, const char* reason);
[[noreturn]] void halt_safe();

} // namespace aryntra::kernel

#endif // ARYNTRA_KERNEL_PANIC_HPP
