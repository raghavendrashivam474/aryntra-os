//! Aryntra OS — M-01 Minimal Rust no_std Prototype Target
//! Purpose: Verify x86-64 no_std compilation and C ABI export

#![no_std]

use core::panic::PanicInfo;

#[no_mangle]
pub extern "C" fn rust_runtime_prototype_add(a: i32, b: i32) -> i32 {
    a.wrapping_add(b)
}

#[panic_handler]
fn panic(_info: &PanicInfo) -> ! {
    loop {}
}