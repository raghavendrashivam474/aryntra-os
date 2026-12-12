#!/usr/bin/env python3
"""
Aryntra OS — Build & Verification Orchestration Engine (M-01)
Supports x86-64 freestanding cross-compilation across Windows and Linux CI.
"""

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
BUILD_DIR = REPO_ROOT / "build"
RUST_TARGET_DIR = BUILD_DIR / "rust-target"

RUST_TARGET = "x86_64-unknown-none"
CLANG_TARGET = "x86_64-unknown-none-elf"

class Toolchain:
    def __init__(self, verbose=False):
        self.verbose = verbose
        self.clang_cpp = self._find_tool(["clang++", "clang++-22", "clang++-21", "clang++-20", "clang++-19", "clang++-18"])
        self.ld_lld = self._find_tool(["ld.lld", "ld.lld-22", "ld.lld-21", "ld.lld-20", "ld.lld-19", "ld.lld-18", "lld"])
        self.nasm = self._find_tool(["nasm"])
        self.cargo = self._find_tool(["cargo"])
        self.rustc = self._find_tool(["rustc"])
        self.llvm_readobj = self._find_tool(["llvm-readobj", "llvm-readelf", "readelf"])
        self.llvm_objdump = self._find_tool(["llvm-objdump", "objdump"])

    def _find_tool(self, candidates):
        user_tools_bin = Path.home() / "Tools" / "LLVM" / "bin"
        paths_to_check = []
        if user_tools_bin.is_dir():
            paths_to_check.append(str(user_tools_bin))
        
        for cand in candidates:
            # Check standard PATH
            found = shutil.which(cand)
            if found:
                return found
            # Check user LLVM directory
            for p in paths_to_check:
                exe_cand = Path(p) / (cand + ".exe" if os.name == "nt" else cand)
                if exe_cand.is_file():
                    return str(exe_cand)
        return candidates[0]

    def run_cmd(self, cmd, desc="Command"):
        if self.verbose:
            print(f"[EXEC] {' '.join(str(c) for c in cmd)}")
        res = subprocess.run(cmd, cwd=str(REPO_ROOT), stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if res.returncode != 0:
            print(f"[-] ERROR: {desc} failed with exit code {res.returncode}", file=sys.stderr)
            if res.stdout:
                print(res.stdout, file=sys.stderr)
            if res.stderr:
                print(res.stderr, file=sys.stderr)
            sys.exit(res.returncode)
        if self.verbose and res.stdout:
            print(res.stdout)
        return res

def build_clean():
    print("[*] Cleaning build artifacts...")
    if BUILD_DIR.exists():
        shutil.rmtree(BUILD_DIR)
    print("[+] Clean complete.")

def build_asm(tc: Toolchain):
    print("[*] Assembling boot prototype (NASM -> ELF64)...")
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    out_obj = BUILD_DIR / "boot_asm.o"
    src = REPO_ROOT / "boot" / "prototype.asm"
    cmd = [tc.nasm, "-f", "elf64", str(src), "-o", str(out_obj)]
    tc.run_cmd(cmd, "NASM assembly")
    print(f"[+] Assembly built: {out_obj.name}")
    return out_obj

def build_cpp(tc: Toolchain):
    print("[*] Compiling kernel prototype (Clang++ -> Freestanding ELF64)...")
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    out_obj = BUILD_DIR / "kernel_cpp.o"
    src = REPO_ROOT / "kernel" / "prototype.cpp"
    cmd = [
        tc.clang_cpp,
        f"--target={CLANG_TARGET}",
        "-std=c++20",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-exceptions",
        "-fno-rtti",
        "-mno-red-zone",
        "-fno-stack-protector",
        "-Wall",
        "-Wextra",
        "-c",
        str(src),
        "-o",
        str(out_obj),
    ]
    tc.run_cmd(cmd, "Clang++ compilation")
    print(f"[+] C++ object built: {out_obj.name}")
    return out_obj

def build_rust(tc: Toolchain):
    print("[*] Compiling runtime prototype (Cargo -> no_std staticlib)...")
    manifest = REPO_ROOT / "runtime" / "Cargo.toml"
    cmd = [
        tc.cargo,
        "build",
        f"--target={RUST_TARGET}",
        "--release",
        "--manifest-path",
        str(manifest),
        "--target-dir",
        str(RUST_TARGET_DIR),
    ]
    tc.run_cmd(cmd, "Cargo build")
    
    # Locate output static library
    lib_path = RUST_TARGET_DIR / RUST_TARGET / "release" / "libruntime_prototype.a"
    if not lib_path.is_file():
        print(f"[-] ERROR: Rust staticlib not found at {lib_path}", file=sys.stderr)
        sys.exit(1)
    
    dst_lib = BUILD_DIR / "libruntime_prototype.a"
    shutil.copy2(lib_path, dst_lib)
    print(f"[+] Rust staticlib built: {dst_lib.name}")
    return dst_lib

def build_link(tc: Toolchain):
    asm_obj = BUILD_DIR / "boot_asm.o"
    cpp_obj = BUILD_DIR / "kernel_cpp.o"
    rust_lib = BUILD_DIR / "libruntime_prototype.a"
    
    if not asm_obj.exists():
        asm_obj = build_asm(tc)
    if not cpp_obj.exists():
        cpp_obj = build_cpp(tc)
    if not rust_lib.exists():
        rust_lib = build_rust(tc)

    print("[*] Linking prototype binary (ld.lld -> ELF64 static executable)...")
    linker_script = REPO_ROOT / "scripts" / "linker" / "prototype.ld"
    out_elf = BUILD_DIR / "aryntra_prototype.elf"
    
    cmd = [
        tc.ld_lld,
        "-T", str(linker_script),
        "-o", str(out_elf),
        str(cpp_obj),
        str(asm_obj),
        str(rust_lib),
    ]
    tc.run_cmd(cmd, "LLD linking")
    print(f"[+] Prototype artifact linked: {out_elf.name}")
    return out_elf

def verify_artifact(tc: Toolchain):
    out_elf = BUILD_DIR / "aryntra_prototype.elf"
    if not out_elf.exists():
        print("[-] Verification failed: build/aryntra_prototype.elf does not exist.", file=sys.stderr)
        sys.exit(1)

    print(f"[*] Verifying artifact integrity: {out_elf.name}...")
    
    # Verify ELF Magic Bytes directly
    with open(out_elf, "rb") as f:
        magic = f.read(4)
        if magic != b"\x7fELF":
            print("[-] FAILED: File does not have valid ELF magic header!", file=sys.stderr)
            sys.exit(1)
        ei_class = f.read(1)
        if ei_class != b"\x02": # 64-bit
            print("[-] FAILED: ELF is not 64-bit class!", file=sys.stderr)
            sys.exit(1)

    print("[+] ELF Magic bytes verified: 64-bit ELF format (7F 45 4C 46, Class 2)")
    
    # Run llvm-readobj or llvm-objdump if available
    try:
        res = subprocess.run([tc.llvm_objdump, "-f", str(out_elf)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if res.returncode == 0:
            for line in res.stdout.splitlines():
                if "file format" in line or "architecture" in line or "start address" in line:
                    print(f"    {line.strip()}")
    except Exception:
        pass

    print("[+] All verification checks PASSED successfully.")

def main():
    parser = argparse.ArgumentParser(description="Aryntra OS Build Orchestration Engine (M-01)")
    parser.add_argument("--target", choices=["all", "asm", "cpp", "rust", "link", "verify", "clean"], default="all")
    parser.add_argument("--verbose", "-v", action="store_true", help="Enable verbose execution output")
    args = parser.parse_args()

    tc = Toolchain(verbose=args.verbose)

    if args.target == "clean":
        build_clean()
    elif args.target == "asm":
        build_asm(tc)
    elif args.target == "cpp":
        build_cpp(tc)
    elif args.target == "rust":
        build_rust(tc)
    elif args.target == "link":
        build_link(tc)
    elif args.target == "verify":
        verify_artifact(tc)
    elif args.target == "all":
        build_clean()
        build_asm(tc)
        build_cpp(tc)
        build_rust(tc)
        build_link(tc)
        verify_artifact(tc)

if __name__ == "__main__":
    main()