# Aryntra OS — MS-02.4 Technical Decisions
**Milestone:** MS-02.4 — CPU Descriptors & Exception Handling  
**Status:** Approved  

---

## TD-01: GDT Layout & Segment Selector Arrangement
### Context
Aryntra OS requires an owned Global Descriptor Table to replace the temporary GDT created by Limine, establish known segment selector values, and provide a 64-bit TSS descriptor slot.
### Decision
Construct a 5-entry GDT:
1. `0x00`: Null Descriptor
2. `0x08`: Kernel Code 64-bit (`CS`, `DPL=0`, `L=1`, `D=0`)
3. `0x10`: Kernel Data 64-bit (`DS/ES/SS`, `DPL=0`, `W=1`)
4. `0x18`–`0x20`: 64-bit TSS Descriptor (16 bytes, occupying GDT entries 3 and 4)

Selectors:
- `KERNEL_CODE_SELECTOR = 0x08`
- `KERNEL_DATA_SELECTOR = 0x10`
- `TSS_SELECTOR = 0x18`

CS reload is executed via a 64-bit far return (`push 0x08; lea rax, [rel .reload]; push rax; retfq`).

---

## TD-02: Task State Segment (TSS) & Double-Fault IST Allocation
### Context
x86-64 long mode requires a valid TSS for privilege stack switching (`RSP0`) and Interrupt Stack Table (`IST`) references. Vector 8 (#DF) must execute on a dedicated stack so that a corrupted kernel execution stack does not cause an immediate triple fault.
### Decision
- Define a packed 104-byte `TSS` struct verified with compile-time assertions.
- Allocate a static 16 KiB array `g_double_fault_stack` in `.bss` with 16-byte alignment.
- Configure `TSS.ist1` to the top of `g_double_fault_stack`.
- Configure `TSS.rsp0` to point to `kernel_boot_stack_top`.
- Load TSS descriptor into GDT entries 3 & 4 and activate via `ltr` with selector `0x18`.

---

## TD-03: IDT Layout & Full 256-Vector Population
### Context
An unpopulated IDT entry triggered by an unexpected interrupt or exception causes a General Protection Fault or Double Fault.
### Decision
- Allocate a 256-entry `IDTGate` array (4096 bytes) in `.bss`.
- Populate vectors 0–31 with dedicated exception stubs (`isr_stub_0` through `isr_stub_31`).
- Configure Vector 8 (#DF) with `ist = 1`.
- Populate vectors 32–255 with a generic default handler (`isr_stub_default`).
- Load IDTR with limit 4095 via `lidt`.

---

## TD-04: Normalized Assembly Exception Frame & Stack Alignment
### Context
The x86-64 CPU pushes error codes for specific exceptions (8, 10, 11, 12, 13, 14, 17, 21, 29, 30) but omits them for others. System V AMD64 ABI requires 16-byte stack alignment prior to calling C++ functions.
### Decision
- Individual stubs for no-error-code vectors push dummy `0` on the stack.
- Individual stubs push the vector number.
- Common stub pushes all 15 general-purpose registers (RAX, RBX, RCX, RDX, RSI, RDI, RBP, R8–R15).
- Frame size on stack before `call`: $40 \text{ (CPU)} + 8 \text{ (ErrCode)} + 8 \text{ (Vector)} + 120 \text{ (GPRs)} = 176 \text{ bytes}$ ($176 \pmod{16} = 0$).
- When `call exception_dispatcher` executes, the 8-byte return address produces $(176 + 8) \pmod{16} = 8$, perfectly adhering to System V ABI.
- `mov rdi, rsp` passes `ExceptionFrame*` to C++.

---

## TD-05: Page Fault (#PF) Diagnostics Contract
### Context
Page faults require immediate inspection of `CR2` and error code bit decoding before any memory operations can alter architectural state.
### Decision
When vector 14 occurs:
1. Assembly / C++ immediately reads `CR2` via inline assembly.
2. Error code bits are decoded:
   - Bit 0: Present (0 = non-present page, 1 = protection violation)
   - Bit 1: Write (0 = read access, 1 = write access)
   - Bit 2: User (0 = supervisor mode, 1 = user mode)
   - Bit 3: Reserved bit violation (1 = reserved bit set in paging tables)
   - Bit 4: Instruction Fetch (1 = instruction fetch access)
   - Bit 5: Protection Key (1 = PKRU violation)
   - Bit 6: Shadow Stack (1 = shadow stack access)
3. Full register state, RIP, and faulting address are printed to COM1 serial.
4. Execution halts deterministically via `panic("EXCEPTION", "Fatal Page Fault")`.
