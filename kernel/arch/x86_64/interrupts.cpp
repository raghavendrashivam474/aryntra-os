// Aryntra OS - Exception & Hardware IRQ Dispatcher Implementation (MS-02.4, MS-03.1)
#include "../../include/arch/x86_64/interrupts.hpp"
#include "../../include/arch/x86_64/gdt.hpp"
#include "../../include/arch/x86_64/tss.hpp"
#include "../../include/arch/x86_64/idt.hpp"
#include "../../include/arch/x86_64/apic/local_apic.hpp"
#include "../../include/serial.hpp"
#include "../../include/execution/stack.hpp"
#include "../../include/execution/scheduler.hpp"
#include "../../include/panic.hpp"

// External stub tables defined in interrupt_stubs.asm
extern "C" const uint64_t isr_stub_table[32];
extern "C" const uint64_t irq_stub_table[224];

namespace aryntra::arch::x86_64 {

namespace {

// IRQ Handler Registration Table (Vectors 32-255)
IrqHandler g_irq_handlers[256] = {nullptr};
uint64_t   g_irq_counts[256]   = {0};
uint64_t   g_spurious_count    = 0;
uint64_t   g_total_irq_count   = 0;

const char* const EXCEPTION_NAMES[32] = {
    "Divide Error (#DE)",
    "Debug (#DB)",
    "Non-Maskable Interrupt (#NMI)",
    "Breakpoint (#BP)",
    "Overflow (#OF)",
    "Bound Range Exceeded (#BR)",
    "Invalid Opcode (#UD)",
    "Device Not Available (#NM)",
    "Double Fault (#DF)",
    "Coprocessor Segment Overrun",
    "Invalid TSS (#TS)",
    "Segment Not Present (#NP)",
    "Stack-Segment Fault (#SS)",
    "General Protection Fault (#GP)",
    "Page Fault (#PF)",
    "Reserved (Vector 15)",
    "x87 Floating-Point Exception (#MF)",
    "Alignment Check (#AC)",
    "Machine Check (#MC)",
    "SIMD Floating-Point Exception (#XM)",
    "Virtualization Exception (#VE)",
    "Control Protection Exception (#CP)",
    "Reserved (Vector 22)",
    "Reserved (Vector 23)",
    "Reserved (Vector 24)",
    "Reserved (Vector 25)",
    "Reserved (Vector 26)",
    "Reserved (Vector 27)",
    "Hypervisor Injection Exception (#HV)",
    "VMM Communication Exception (#VC)",
    "Security Exception (#SX)",
    "Reserved (Vector 31)"
};

inline uint64_t read_cr2() {
    uint64_t cr2_val;
    asm volatile("mov %%cr2, %0" : "=r"(cr2_val));
    return cr2_val;
}

void dump_registers(const ExceptionFrame* frame) {
    using namespace aryntra::kernel::serial;
    write_str("[EXCEPTION] RAX: "); write_hex64(frame->rax);
    write_str("  RBX: "); write_hex64(frame->rbx);
    write_str("  RCX: "); write_hex64(frame->rcx);
    write_line("");
    write_str("[EXCEPTION] RDX: "); write_hex64(frame->rdx);
    write_str("  RSI: "); write_hex64(frame->rsi);
    write_str("  RDI: "); write_hex64(frame->rdi);
    write_line("");
    write_str("[EXCEPTION] RBP: "); write_hex64(frame->rbp);
    write_str("  RSP: "); write_hex64(frame->rsp);
    write_str("  R8 : "); write_hex64(frame->r8);
    write_line("");
    write_str("[EXCEPTION] R9 : "); write_hex64(frame->r9);
    write_str("  R10: "); write_hex64(frame->r10);
    write_str("  R11: "); write_hex64(frame->r11);
    write_line("");
    write_str("[EXCEPTION] R12: "); write_hex64(frame->r12);
    write_str("  R13: "); write_hex64(frame->r13);
    write_str("  R14: "); write_hex64(frame->r14);
    write_line("");
    write_str("[EXCEPTION] R15: "); write_hex64(frame->r15);
    write_line("");
}

void handle_page_fault_diagnostics(const ExceptionFrame* frame) {
    using namespace aryntra::kernel::serial;
    uint64_t cr2 = read_cr2();
    uint64_t err = frame->error_code;

    write_str("[EXCEPTION] Fault Address (CR2): ");
    write_hex64(cr2);
    write_line("");
    write_str("[EXCEPTION] Error Code: ");
    write_hex64(err);
    write_line("");

    // WP-06: Bounded, allocation-free stack guard violation triage
    uint64_t guard_tid = 0;
    uint32_t guard_slot = 0;
    if (aryntra::execution::check_stack_guard_violation(cr2, guard_tid, guard_slot)) {
        write_line("[FAULT] TYPE=KERNEL_STACK_GUARD");
        write_str("[FAULT] ADDRESS=");
        write_hex64(cr2);
        write_line("");
        write_str("[STACK] THREAD_ID=");
        write_u64(guard_tid);
        write_line("");
        write_str("[STACK] SLOT=");
        write_u64(guard_slot);
        write_line("");
        write_line("[STACK] GUARD_VIOLATION=CONFIRMED");
    }

    write_str("[EXCEPTION] Cause: ");
    if (err & (1ULL << 0)) {
        write_line("Page-level protection violation");
    } else {
        write_line("Non-present page");
    }

    write_str("[EXCEPTION] Access: ");
    if (err & (1ULL << 1)) {
        write_line("Write");
    } else {
        write_line("Read");
    }

    write_str("[EXCEPTION] Privilege: ");
    if (err & (1ULL << 2)) {
        write_line("User");
    } else {
        write_line("Supervisor");
    }

    if (err & (1ULL << 3)) {
        write_line("[EXCEPTION] Reserved Bit Violation: Yes");
    }

    write_str("[EXCEPTION] Instruction Fetch: ");
    if (err & (1ULL << 4)) {
        write_line("Yes");
    } else {
        write_line("No");
    }

    if (err & (1ULL << 5)) {
        write_line("[EXCEPTION] Protection Key: Violation");
    }

    if (err & (1ULL << 6)) {
        write_line("[EXCEPTION] Shadow Stack: Violation");
    }
}

} // namespace

const char* get_exception_name(uint64_t vector) {
    if (vector < 32) {
        return EXCEPTION_NAMES[vector];
    }
    return "Hardware IRQ / External Vector";
}

bool register_irq_handler(uint8_t vector, IrqHandler handler) {
    if (vector < 32 || handler == nullptr) {
        return false;
    }
    if (g_irq_handlers[vector] != nullptr) {
        return false; // Reject duplicate registration without explicit unregister
    }
    g_irq_handlers[vector] = handler;
    return true;
}

bool unregister_irq_handler(uint8_t vector) {
    if (vector < 32) {
        return false;
    }
    g_irq_handlers[vector] = nullptr;
    return true;
}

uint64_t get_irq_count(uint8_t vector) {
    return g_irq_counts[vector];
}

uint64_t get_total_irq_count() {
    return g_total_irq_count;
}

uint64_t get_spurious_irq_count() {
    return g_spurious_count;
}

bool initialize_descriptors() {
    using namespace aryntra::kernel::serial;

    // 1. Initialize & load GDT
    write_line("[GDT] Initializing Global Descriptor Table");
    auto& gdt = GDTManager::instance();
    gdt.initialize();

    // 2. Initialize TSS & Double-Fault Stack
    write_line("[TSS] Initializing Task State Segment");
    auto& tss = TSSManager::instance();
    tss.initialize();
    write_line("[TSS] Double-fault IST stack configured");

    // Load GDT with TSS descriptor installed
    gdt.load();
    write_line("[GDT] GDT loaded successfully");

    // Load Task Register
    tss.load();
    write_line("[TSS] Task Register loaded successfully");

    // 3. Initialize & load IDT
    write_line("[IDT] Initializing Interrupt Descriptor Table");
    auto& idt = IDTManager::instance();
    idt.initialize();

    // Install exception vectors 0-31
    for (uint8_t vec = 0; vec < 32; ++vec) {
        uint8_t ist = (vec == ExceptionVector::DOUBLE_FAULT) ? 1 : 0;
        idt.set_gate(vec, isr_stub_table[vec], ist, IDTAttributes::INTERRUPT_GATE_RING0);
    }
    write_line("[IDT] CPU exception handlers installed: 0-31");

    // Install hardware IRQ vectors 32-255 with distinct returning stubs
    for (size_t vec = 32; vec < IDTManager::IDT_ENTRY_COUNT; ++vec) {
        idt.set_gate(static_cast<uint8_t>(vec), irq_stub_table[vec - 32], 0, IDTAttributes::INTERRUPT_GATE_RING0);
    }
    write_line("[IDT] 256 descriptor gates populated");

    // Load IDTR
    idt.load();
    write_line("[IDT] IDTR loaded successfully");
    write_line("[EXCEPTION] Exception infrastructure initialized");
    write_line("[STATUS] Aryntra CPU descriptor subsystem operational");

    return true;
}

} // namespace aryntra::arch::x86_64

extern "C" [[noreturn]] void exception_dispatcher(aryntra::arch::x86_64::ExceptionFrame* frame) {
    using namespace aryntra::kernel;
    using namespace aryntra::kernel::serial;
    using namespace aryntra::arch::x86_64;

    write_line("");
    write_line("================================");
    write_line("       ARYNTRA EXCEPTION");
    write_line("================================");
    write_line("");

    write_str("[EXCEPTION] ");
    write_line(get_exception_name(frame->vector));
    write_str("[EXCEPTION] Vector: ");
    write_u64(frame->vector);
    write_line("");

    if (frame->vector == ExceptionVector::PAGE_FAULT) {
        handle_page_fault_diagnostics(frame);
    } else {
        write_str("[EXCEPTION] Error Code: ");
        write_hex64(frame->error_code);
        write_line("");
    }

    write_str("[EXCEPTION] Instruction Pointer (RIP): ");
    write_hex64(frame->rip);
    write_line("");
    write_str("[EXCEPTION] Code Segment (CS): ");
    write_hex64(frame->cs);
    write_line("");
    write_str("[EXCEPTION] CPU Flags (RFLAGS): ");
    write_hex64(frame->rflags);
    write_line("");
    write_str("[EXCEPTION] Stack Pointer (RSP): ");
    write_hex64(frame->rsp);
    write_line("");
    write_str("[EXCEPTION] Stack Segment (SS): ");
    write_hex64(frame->ss);
    write_line("");
    write_line("");

    write_line("[EXCEPTION] Register State:");
    dump_registers(frame);
    write_line("");

    panic("EXCEPTION", "Fatal CPU exception");
}

extern "C" void irq_dispatcher(aryntra::arch::x86_64::ExceptionFrame* frame) {
    using namespace aryntra::arch::x86_64;

    uint8_t vector = static_cast<uint8_t>(frame->vector);

    // 1. Spurious Interrupt Handling (Vector 0xFF / 255):
    //    Per Intel SDM Vol 3A, spurious interrupts MUST NOT be acknowledged with an EOI.
    if (vector == apic::VectorAllocation::LAPIC_SPURIOUS) {
        g_spurious_count++;
        return;
    }

    // 2. Accounting
    g_total_irq_count++;
    g_irq_counts[vector]++;

    // 3. Dispatch to registered handler if present
    IrqHandler handler = g_irq_handlers[vector];
    if (handler != nullptr) {
        handler(frame);
    }

    // 4. Send End of Interrupt (EOI) to Local APIC
    apic::LocalApic::instance().send_eoi();

    // 5. Timer-Driven Preemptive Scheduling Hook (MS-04 WP-05)
    if (vector == apic::VectorAllocation::LAPIC_TIMER) {
        aryntra::execution::Scheduler::instance().on_timer_tick();
    }
}
