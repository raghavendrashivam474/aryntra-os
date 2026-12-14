; Aryntra OS - CPU Exception & Hardware IRQ Assembly Entry Stubs (MS-02.4, MS-03.1)
; Normalizes CPU exception entry, handles error code variance, generates
; dedicated returning stubs for hardware IRQ vectors 32-255, preserves
; general-purpose registers, enforces System V AMD64 stack alignment, and
; bridges execution into C++ exception and IRQ dispatchers.

bits 64
default rel

extern exception_dispatcher
extern irq_dispatcher

section .text

; ---------------------------------------------------------------------------
; Macros for CPU Exceptions (Vectors 0-31)
; ---------------------------------------------------------------------------

; Macro for exceptions that DO NOT push an error code (pushes dummy 0)
%macro ISR_NOERRCODE 1
global isr_stub_%1
isr_stub_%1:
    push qword 0        ; Push dummy error code
    push qword %1       ; Push vector number
    jmp isr_common_stub
%endmacro

; Macro for exceptions that DO push an error code
%macro ISR_ERRCODE 1
global isr_stub_%1
isr_stub_%1:
    ; CPU already pushed error code
    push qword %1       ; Push vector number
    jmp isr_common_stub
%endmacro

; CPU Exception Vectors 0-31
ISR_NOERRCODE 0   ; #DE Divide Error
ISR_NOERRCODE 1   ; #DB Debug
ISR_NOERRCODE 2   ; NMI Non-Maskable Interrupt
ISR_NOERRCODE 3   ; #BP Breakpoint
ISR_NOERRCODE 4   ; #OF Overflow
ISR_NOERRCODE 5   ; #BR Bound Range Exceeded
ISR_NOERRCODE 6   ; #UD Invalid Opcode
ISR_NOERRCODE 7   ; #NM Device Not Available
ISR_ERRCODE   8   ; #DF Double Fault (Pushes 0)
ISR_NOERRCODE 9   ; Coprocessor Segment Overrun
ISR_ERRCODE   10  ; #TS Invalid TSS
ISR_ERRCODE   11  ; #NP Segment Not Present
ISR_ERRCODE   12  ; #SS Stack-Segment Fault
ISR_ERRCODE   13  ; #GP General Protection Fault
ISR_ERRCODE   14  ; #PF Page Fault
ISR_NOERRCODE 15  ; Reserved
ISR_NOERRCODE 16  ; #MF x87 Floating-Point Exception
ISR_ERRCODE   17  ; #AC Alignment Check
ISR_NOERRCODE 18  ; #MC Machine Check
ISR_NOERRCODE 19  ; #XM SIMD Floating-Point Exception
ISR_NOERRCODE 20  ; #VE Virtualization Exception
ISR_ERRCODE   21  ; #CP Control Protection Exception
ISR_NOERRCODE 22  ; Reserved
ISR_NOERRCODE 23  ; Reserved
ISR_NOERRCODE 24  ; Reserved
ISR_NOERRCODE 25  ; Reserved
ISR_NOERRCODE 26  ; Reserved
ISR_NOERRCODE 27  ; Reserved
ISR_NOERRCODE 28  ; #HV Hypervisor Injection Exception
ISR_ERRCODE   29  ; #VC VMM Communication Exception
ISR_ERRCODE   30  ; #SX Security Exception
ISR_NOERRCODE 31  ; Reserved

; ---------------------------------------------------------------------------
; Macros for Hardware IRQs (Vectors 32-255)
; ---------------------------------------------------------------------------

%macro IRQ_STUB 1
global irq_stub_%1
irq_stub_%1:
    push qword 0        ; Push dummy error code (normalizes ExceptionFrame layout)
    push qword %1       ; Push vector number
    jmp irq_common_stub
%endmacro

; Generate IRQ Stubs 32-255 (224 distinct entry points)
%assign i 32
%rep 224
    IRQ_STUB i
%assign i i+1
%endrep

; ---------------------------------------------------------------------------
; Common Assembly Bridge to C++ Exception Dispatcher (Non-Returning)
; ---------------------------------------------------------------------------
isr_common_stub:
    ; 1. Preserve all 15 general-purpose registers
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    ; 2. Enforce System V AMD64 ABI invariants:
    ;    - Direction flag DF must be cleared
    ;    - RDI = 1st parameter (pointer to ExceptionFrame at RSP)
    cld
    mov rdi, rsp

    ; 3. Call C++ exception dispatcher (terminal)
    call exception_dispatcher

    ; 4. Fallback recovery path if dispatcher ever returns:
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax
    add rsp, 16
    iretq

; ---------------------------------------------------------------------------
; Common Assembly Bridge to C++ IRQ Dispatcher (Returning via iretq)
; ---------------------------------------------------------------------------
irq_common_stub:
    ; 1. Preserve all 15 general-purpose registers
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    ; 2. Enforce System V AMD64 ABI invariants:
    ;    - Direction flag DF must be cleared
    ;    - RDI = 1st parameter (pointer to ExceptionFrame at RSP)
    cld
    mov rdi, rsp

    ; 3. Call C++ hardware IRQ dispatcher
    call irq_dispatcher

    ; 4. Restore register context and return to interrupted instruction
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax

    ; Drop normalized vector and dummy error code
    add rsp, 16

    ; Return from interrupt (restores RIP, CS, RFLAGS, RSP, SS)
    iretq

; ---------------------------------------------------------------------------
; Descriptor Stub Tables
; ---------------------------------------------------------------------------
section .rodata
align 8

; Exception Stub Table (Vectors 0-31)
global isr_stub_table
isr_stub_table:
%assign i 0
%rep 32
    dq isr_stub_%+i
%assign i i+1
%endrep

; Hardware IRQ Stub Table (Vectors 32-255)
global irq_stub_table
irq_stub_table:
%assign i 32
%rep 224
    dq irq_stub_%+i
%assign i i+1
%endrep
