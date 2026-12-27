; Aryntra OS - x86-64 Context Switch & Entry Trampoline (MS-04)
[bits 64]
[default rel]

global aryntra_context_switch
global aryntra_thread_entry_trampoline
extern aryntra_thread_exit_handler

section .text

; void aryntra_context_switch(ThreadContext* prev [rdi], const ThreadContext* next [rsi])
aryntra_context_switch:
    ; Check if prev context pointer is null (e.g. initial scheduler bootstrap switch)
    test rdi, rdi
    jz .restore_next

    ; 1. Save callee-saved registers to prev context
    ; ThreadContext layout:
    ;   0: r15, 8: r14, 16: r13, 24: r12, 32: rbx, 40: rbp
    ; 120: rip, 128: rsp, 136: rflags
    mov [rdi + 0],  r15
    mov [rdi + 8],  r14
    mov [rdi + 16], r13
    mov [rdi + 24], r12
    mov [rdi + 32], rbx
    mov [rdi + 40], rbp

    ; Save return address (current top of stack [rsp]) as prev->rip
    mov rax, [rsp]
    mov [rdi + 120], rax

    ; Save RSP after ret would pop (rsp + 8) as prev->rsp
    lea rax, [rsp + 8]
    mov [rdi + 128], rax

    ; Save rflags
    pushfq
    pop rax
    mov [rdi + 136], rax

.restore_next:
    ; 2. Switch to next stack
    mov rsp, [rsi + 128]

    ; 3. Push next->rip so 'ret' pops and jumps to it
    push qword [rsi + 120]

    ; 4. Restore callee-saved registers
    mov r15, [rsi + 0]
    mov r14, [rsi + 8]
    mov r13, [rsi + 16]
    mov r12, [rsi + 24]
    mov rbx, [rsi + 32]
    mov rbp, [rsi + 40]

    ; 5. Restore argument / scratch registers
    mov rdi, [rsi + 112]    ; next->rdi
    mov rsi, [rsi + 104]    ; next->rsi

    ; 6. Return into next thread's execution context
    ret

; Trampoline for initial thread execution
aryntra_thread_entry_trampoline:
    ; Enable interrupts for supervisor thread execution
    sti

    ; Call entry function: entry point in r12, argument in r13 / rdi
    mov rdi, r13
    call r12

    ; If entry function returns, transfer to thread exit handler
    call aryntra_thread_exit_handler

.hang:
    cli
    hlt
    jmp .hang