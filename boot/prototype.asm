; Aryntra OS — M-01 Minimal Assembly Prototype Target
; Purpose: Verify x86-64 ELF64 assembly compilation and symbol export

section .text
global asm_prototype_stub

asm_prototype_stub:
    mov eax, 0x1337
    ret