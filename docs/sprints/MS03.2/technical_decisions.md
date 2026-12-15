# MS-03.2 Technical Decisions: Kernel Heap Subsystem

## 1. Two-Layer Architecture
- **Backing Layer (`HeapRegionManager`):** Manages virtual page reservations and physical frame lifecycles.
- **Intrusive Free-List Layer (`FreeListAllocator`):** Manages variable-sized allocations inside mapped regions using boundary tag blocks.

## 2. Heap Virtual Range and Sizing
- **Virtual Base:** `0xFFFFA00000000000ULL` (PML4 Slot 320).
- **Initial Heap Size:** 2 MiB (512 pages).
- **Growth Increment:** Minimum 2 MiB, dynamically scaled for larger allocations.
- **Virtual Heap Capacity:** 1 GiB.

## 3. Memory Ownership Protocol
1. **Physical Frames:** PMM owns physical frames. The heap acquires frames and records them in a region frame ledger. Upon region teardown, frames are returned to PMM via `release_frame()`.
2. **Virtual Mappings:** VMM owns page tables. The heap requests page mappings with `PageFlags::PRESENT | PageFlags::WRITABLE`.
3. **User Allocations:** The caller owns the memory between `allocate()` and `deallocate()`. Headers are stored immediately before the payload.

## 4. Block Structure & Alignment
- **Block Header:** 32 bytes, 16-byte aligned.
  - `magic` (uint32_t): `0x41525948` ("ARYH") when allocated, `0x46524545` ("FREE") when free.
  - `flags` (uint32_t): Bit 0 = Allocated/Free.
  - `payload_size` (uint64_t): Size of usable memory following header.
  - `prev_physical_size` (uint64_t): Size of physically preceding block for backward coalescing.
  - `reserved` (uint64_t): Padding maintaining 32-byte header size.
- **Free Node Overlay:** Intrusive pointers (`next_free`, `prev_free`) stored in the payload area of free blocks.
- **Minimum Block Size:** 48 bytes (32-byte header + 16-byte minimum payload).
- **Default Alignment:** 16 bytes.

## 5. Failure and Safety Invariants
- Integer overflow checks on all size calculations (`size + header_size + alignment`).
- Zero-byte requests return `nullptr`.
- Alignment must be a non-zero power of two and multiple of 16; otherwise returns `nullptr`.
- `deallocate(nullptr)` is a safe no-op.
- Double-free and corruption of header magic values are detected and safely rejected without kernel panic.
