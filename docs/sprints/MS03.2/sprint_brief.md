# MS-03.2 Sprint Brief: Kernel Heap & Dynamic Memory Allocator

- **Milestone:** MS-03.2
- **Previous Baseline:** v-M-03.1 (commit `5d2b9c3`)
- **Target Architecture:** x86-64 (Limine Higher-Half, Freestanding C++20 / NASM ELF64)
- **Primary Validation:** QEMU (SeaBIOS & OVMF UEFI)

## Objectives
1. Design and implement a reliable byte-granularity dynamic memory allocator (`kmalloc`, `kfree`, `kmalloc_aligned`).
2. Implement a two-layer memory architecture:
   - **Layer 1: Heap Region Manager (Backing Provider)** acquiring and releasing 4 KiB physical frames from PMM and mapping them into canonical higher-half virtual address space via VMM.
   - **Layer 2: Intrusive Free-List Allocator** with header metadata, boundary tag indexing, first-fit block search, block splitting, and adjacent free-block coalescing.
3. Establish strict memory ownership rules across physical frames, virtual pages, and user allocations.
4. Integrate into `kernel_main()` prior to interrupt enablement (`sti`), verifying integrity with comprehensive self-tests.
5. Maintain zero regression across existing boot, PMM, VMM, exception, interrupt, and timer subsystems.
