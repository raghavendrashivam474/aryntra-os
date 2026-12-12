; Aryntra OS - MS-02.1 x86-64 Kernel Entry Point & Low-Level Primitives
; Receives control in 64-bit Long Mode from the bootloader, initializes
; CPU control registers (SSE / CR0 / CR4), establishes Aryntra's owned
; 16-byte-aligned stack, and jumps into C++ boot handoff.

bits 64
default rel

extern aryntra_boot_handoff_entry

section .bss
align 16
global kernel_boot_stack_bottom
global kernel_boot_stack_top
kernel_boot_stack_bottom:
    resb 65536 ; 64 KiB deterministic early kernel stack
kernel_boot_stack_top:

section .text
global _start
global aryntra_kernel_entry
_start:
aryntra_kernel_entry:
    cli
    cld

    ; Initialize CR0 and CR4 for SSE support (OSFXSR | OSXMMEXCPT)
    mov rax, cr0
    and ax, 0xFFFB      ; Clear CR0.EM (coprocessor emulation)
    or ax, 0x0002       ; Set CR0.MP (monitor coprocessor)
    mov cr0, rax

    mov rax, cr4
    or ax, (3 << 9)     ; Set CR4.OSFXSR (bit 9) and CR4.OSXMMEXCPT (bit 10)
    mov cr4, rax

    ; Switch to Aryntra-owned 16-byte aligned stack
    lea rsp, [kernel_boot_stack_top]
    xor rbp, rbp

    ; Pass stack top in RDI (System V AMD64 ABI 1st argument)
    mov rdi, rsp
    call aryntra_boot_handoff_entry

    ; Unconditional fallback halt if handoff ever returns
global aryntra_arch_halt
aryntra_arch_halt:
    cli
.halt_loop:
    hlt
    jmp .halt_loop