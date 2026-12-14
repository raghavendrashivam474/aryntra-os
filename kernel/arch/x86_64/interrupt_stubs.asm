; Aryntra OS - CPU Exception & Interrupt Assembly Entry Stubs (MS-02.4)
; Normalizes CPU exception entry, handles error code variance, preserves
; general-purpose registers, enforces System V AMD64 stack alignment, and
; bridges execution into the C++ exception dispatcher.

bits 64
default rel

extern exception_dispatcher

section .text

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

; Default handler for unexpected interrupts (vectors 32-255)
global isr_stub_default
isr_stub_default:
    push qword 0        ; Push dummy error code
    push qword 255      ; Push vector marker 255
    jmp isr_common_stub

; Common Assembly Bridge to C++ Exception Dispatcher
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

    ; 3. Call C++ dispatcher (pushed return address maintains 16-byte stack alignment)
    call exception_dispatcher

    ; 4. In case the dispatcher returns (non-fatal recovery path):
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

    ; Drop vector and error code
    add rsp, 16

    ; Return from interrupt
    iretq

section .rodata
align 8
global isr_stub_table
isr_stub_table:
%assign i 0
%rep 32
    dq isr_stub_%+i
%assign i i+1
%endrep
