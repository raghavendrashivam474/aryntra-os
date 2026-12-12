// Aryntra OS - Minimal x86-64 16550 UART Serial Driver (COM1 0x3F8)

#include "include/serial.hpp"

namespace {

constexpr uint16_t COM1_PORT = 0x3F8;
bool g_serial_ready = false;

inline void outb(uint16_t port, uint8_t val) {
    asm volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    asm volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

inline bool is_transmit_empty() {
    return (inb(COM1_PORT + 5) & 0x20) != 0;
}

} // namespace

namespace aryntra::kernel::serial {

bool init() {
    outb(COM1_PORT + 1, 0x00); // Disable all UART interrupts
    outb(COM1_PORT + 3, 0x80); // Enable DLAB (set baud rate divisor)
    outb(COM1_PORT + 0, 0x01); // Divisor 1 (115200 baud, lo byte)
    outb(COM1_PORT + 1, 0x00); // Divisor hi byte
    outb(COM1_PORT + 3, 0x03); // 8 bits, no parity, one stop bit (8N1)
    outb(COM1_PORT + 2, 0xC7); // Enable FIFO, clear TX/RX queues, 14-byte threshold
    outb(COM1_PORT + 4, 0x0B); // IRQs enabled, RTS/DSR set

    g_serial_ready = true;
    return true;
}

bool is_initialized() {
    return g_serial_ready;
}

void write_char(char c) {
    if (!g_serial_ready) {
        return;
    }
    if (c == '\n') {
        while (!is_transmit_empty()) {
            asm volatile("pause");
        }
        outb(COM1_PORT, '\r');
    }
    while (!is_transmit_empty()) {
        asm volatile("pause");
    }
    outb(COM1_PORT, static_cast<uint8_t>(c));
}

void write_str(const char* str) {
    if (!str) {
        return;
    }
    while (*str) {
        write_char(*str++);
    }
}

void write_line(const char* str) {
    write_str(str);
    write_char('\n');
}

void write_u64(uint64_t value) {
    char buf[21];
    int i = 20;
    buf[i] = '\0';
    if (value == 0) {
        write_char('0');
        return;
    }
    while (value > 0 && i > 0) {
        buf[--i] = static_cast<char>('0' + (value % 10));
        value /= 10;
    }
    write_str(&buf[i]);
}

void write_hex64(uint64_t value) {
    constexpr char hex_digits[] = "0123456789ABCDEF";
    write_str("0x");
    for (int shift = 60; shift >= 0; shift -= 4) {
        uint8_t nibble = static_cast<uint8_t>((value >> shift) & 0xF);
        write_char(hex_digits[nibble]);
    }
}

} // namespace aryntra::kernel::serial