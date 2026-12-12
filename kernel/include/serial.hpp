// Aryntra OS - Minimal Early Serial Diagnostic Interface (MS-02.1)
// Provides COM1 (0x3F8) output for early kernel bring-up and panic reporting.

#ifndef ARYNTRA_KERNEL_SERIAL_HPP
#define ARYNTRA_KERNEL_SERIAL_HPP

#include <stdint.h>

namespace aryntra::kernel::serial {

bool init();
bool is_initialized();
void write_char(char c);
void write_str(const char* str);
void write_line(const char* str);
void write_u64(uint64_t value);
void write_hex64(uint64_t value);

} // namespace aryntra::kernel::serial

#endif // ARYNTRA_KERNEL_SERIAL_HPP
