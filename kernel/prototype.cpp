// Aryntra OS — M-01 Minimal Freestanding C++ Prototype Target
// Purpose: Verify x86-64 freestanding C++ compilation, ABI boundary, and symbol export

extern "C" int asm_prototype_stub(void);
extern "C" int rust_runtime_prototype_add(int a, int b);

extern "C" int aryntra_kernel_prototype_entry(void) {
    int seed = asm_prototype_stub();
    int result = rust_runtime_prototype_add(seed, 0x2A);
    return result;
}