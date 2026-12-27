#!/usr/bin/env python3
"""
Aryntra OS — Build & Verification Orchestration Engine (MS-02.1, MS-02.2, MS-02.3, MS-02.4)
Cross-platform build system for x86-64 freestanding prototype, bootable
kernel, FAT16 disk image packaging, automated QEMU execution/verification,
and controlled CPU exception triage testing.
"""

import argparse
import hashlib
import math
import os
import shutil
import struct
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
BUILD_DIR = REPO_ROOT / "build"
CACHE_DIR = BUILD_DIR / "limine-cache"
RUST_TARGET_DIR = BUILD_DIR / "rust-target"

RUST_TARGET = "x86_64-unknown-none"
CLANG_TARGET = "x86_64-unknown-none-elf"

LIMINE_VERSION = "v8.7.0-binary"
LIMINE_BASE_URL = f"https://raw.githubusercontent.com/limine-bootloader/limine/{LIMINE_VERSION}"

# Pinned SHA-256 hashes for binary assets fetched into build/limine-cache/
PINNED_HASHES = {
    "limine-bios.sys": "b94bd7ae8a7faf58c7c9ba727b7becfe2f5161b2c5b60096e98853aa263f5150",
    "BOOTX64.EFI": "51ca2b20ed14bbc678a396cdfb0c1d941acbc155cabebc9bfafabe4cdae1be73",
    "limine-bios-hdd.h": "2b58563f9f274b5abc49637f3e70d798fbe4dd03ec5974fa2733a33e320ca2b0",
    "limine.c": "bf95953c35a342d9c5b83a88a8c18933a662b6af5c00a3edc131daefe748dc47",
    "limine.exe": "4ce7b2f211b7ec6f47409671ada077560638ac802b9d28fc9aaa294d00586da4",
}


class Toolchain:
    def __init__(self, verbose=False):
        self.verbose = verbose
        self.clang_cpp = self._find_tool(["clang++", "clang++-22", "clang++-21", "clang++-20", "clang++-19", "clang++-18"])
        self.clang_c = self._find_tool(["clang", "clang-22", "clang-21", "clang-20", "clang-19", "clang-18", "gcc"])
        self.ld_lld = self._find_tool(["ld.lld", "ld.lld-22", "ld.lld-21", "ld.lld-20", "ld.lld-19", "ld.lld-18", "lld"])
        self.nasm = self._find_tool(["nasm"])
        self.cargo = self._find_tool(["cargo"])
        self.rustc = self._find_tool(["rustc"])
        self.llvm_objdump = self._find_optional_tool(["llvm-objdump", "objdump"])
        self.qemu = self._find_qemu()

    def _find_tool(self, candidates):
        for name in candidates:
            path = shutil.which(name)
            if path:
                return path
        print(f"[-] ERROR: Required tool not found: {candidates[0]}", file=sys.stderr)
        sys.exit(1)

    def _find_optional_tool(self, candidates):
        for name in candidates:
            path = shutil.which(name)
            if path:
                return path
        return None

    def _find_qemu(self):
        env_qemu = os.environ.get("ARYNTRA_QEMU")
        if env_qemu and Path(env_qemu).is_file():
            return env_qemu
        for name in ["qemu-system-x86_64", "qemu-system-x86_64.exe"]:
            path = shutil.which(name)
            if path:
                return path
        if os.name == "nt":
            for default_dir in [Path(r"C:\Program Files\qemu"), Path(r"C:\qemu")]:
                p = default_dir / "qemu-system-x86_64.exe"
                if p.is_file():
                    return str(p)
        return "qemu-system-x86_64"

    def run_cmd(self, cmd, desc="Command", capture_output=True):
        if self.verbose:
            print(f"[EXEC] {' '.join(str(c) for c in cmd)}")
        res = subprocess.run(
            cmd,
            cwd=str(REPO_ROOT),
            stdout=subprocess.PIPE if capture_output else None,
            stderr=subprocess.PIPE if capture_output else None,
            text=True if capture_output else False,
        )
        if res.returncode != 0:
            print(f"[-] ERROR: {desc} failed with exit code {res.returncode}", file=sys.stderr)
            if capture_output and res.stdout:
                print(res.stdout, file=sys.stderr)
            if capture_output and res.stderr:
                print(res.stderr, file=sys.stderr)
            sys.exit(res.returncode)
        if self.verbose and capture_output and res.stdout:
            print(res.stdout)
        return res


def build_clean():
    print("[*] Cleaning build artifacts...")
    if BUILD_DIR.exists():
        for item in BUILD_DIR.iterdir():
            if item.name == "limine-cache":
                continue  # Preserve cached third-party assets across clean
            if item.is_dir():
                shutil.rmtree(item)
            else:
                item.unlink()
    print("[+] Clean complete.")


# --- M-01 Baseline Targets (Preserved) ---

def build_asm_prototype(tc: Toolchain):
    print("[*] Assembling boot prototype (NASM -> ELF64)...")
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    out_obj = BUILD_DIR / "boot_asm.o"
    src = REPO_ROOT / "boot" / "prototype.asm"
    cmd = [tc.nasm, "-f", "elf64", str(src), "-o", str(out_obj)]
    tc.run_cmd(cmd, "NASM prototype assembly")
    print(f"[+] Assembly built: {out_obj.name}")
    return out_obj


def build_cpp_prototype(tc: Toolchain):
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
    tc.run_cmd(cmd, "Clang++ prototype compilation")
    print(f"[+] C++ object built: {out_obj.name}")
    return out_obj


def build_rust_runtime(tc: Toolchain):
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
    tc.run_cmd(cmd, "Cargo runtime build")

    lib_path = RUST_TARGET_DIR / RUST_TARGET / "release" / "libruntime_prototype.a"
    if not lib_path.is_file():
        print(f"[-] ERROR: Rust staticlib not found at {lib_path}", file=sys.stderr)
        sys.exit(1)

    dst_lib = BUILD_DIR / "libruntime_prototype.a"
    shutil.copy2(lib_path, dst_lib)
    print(f"[+] Rust staticlib built: {dst_lib.name}")
    return dst_lib


def build_link_prototype(tc: Toolchain):
    asm_obj = BUILD_DIR / "boot_asm.o"
    cpp_obj = BUILD_DIR / "kernel_cpp.o"
    rust_lib = BUILD_DIR / "libruntime_prototype.a"

    if not asm_obj.exists():
        asm_obj = build_asm_prototype(tc)
    if not cpp_obj.exists():
        cpp_obj = build_cpp_prototype(tc)
    if not rust_lib.exists():
        rust_lib = build_rust_runtime(tc)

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
    tc.run_cmd(cmd, "LLD prototype linking")
    print(f"[+] Prototype artifact linked: {out_elf.name}")
    return out_elf


# --- MS-02.1 - MS-02.4 Kernel Targets ---

def build_kernel_objects(tc: Toolchain, extra_defines=None):
    if extra_defines is None:
        extra_defines = []
    print("[*] Compiling kernel objects (MS-02.1 - MS-02.4)...")
    BUILD_DIR.mkdir(parents=True, exist_ok=True)

    # 1a. Assembly entry
    entry_asm = REPO_ROOT / "boot" / "entry.asm"
    entry_obj = BUILD_DIR / "boot_entry.o"
    tc.run_cmd([tc.nasm, "-f", "elf64", str(entry_asm), "-o", str(entry_obj)], "NASM kernel entry assembly")

    # 1b. Exception / Interrupt Assembly Stubs (MS-02.4)
    stubs_asm = REPO_ROOT / "kernel" / "arch" / "x86_64" / "interrupt_stubs.asm"
    stubs_obj = BUILD_DIR / "interrupt_stubs.o"
    tc.run_cmd([tc.nasm, "-f", "elf64", str(stubs_asm), "-o", str(stubs_obj)], "NASM interrupt stubs assembly")

    ctx_asm = REPO_ROOT / "kernel" / "arch" / "x86_64" / "context_switch.asm"
    ctx_obj = BUILD_DIR / "context_switch.o"
    tc.run_cmd([tc.nasm, "-f", "elf64", str(ctx_asm), "-o", str(ctx_obj)], "NASM context switch assembly")

    # 2. C++ source files
    cpp_sources = [
        ("boot/handoff.cpp", "boot_handoff.o"),
        ("kernel/serial.cpp", "kernel_serial.o"),
        ("kernel/memory/physical_memory.cpp", "kernel_pmm.o"),
        ("kernel/memory/virtual_memory.cpp", "kernel_vmm.o"),
        ("kernel/memory/kernel_heap.cpp", "kernel_heap.o"),
        ("kernel/arch/x86_64/gdt.cpp", "kernel_gdt.o"),
        ("kernel/arch/x86_64/tss.cpp", "kernel_tss.o"),
        ("kernel/arch/x86_64/idt.cpp", "kernel_idt.o"),
        ("kernel/arch/x86_64/interrupts.cpp", "kernel_interrupts.o"),
        ("kernel/arch/x86_64/apic/local_apic.cpp", "kernel_local_apic.o"),
        ("kernel/arch/x86_64/apic/io_apic.cpp", "kernel_io_apic.o"),
        ("kernel/arch/x86_64/timer/lapic_timer.cpp", "kernel_lapic_timer.o"),
                ("kernel/execution/stack.cpp", "kernel_exec_stack.o"),
        ("kernel/execution/task.cpp", "kernel_exec_task.o"),
        ("kernel/execution/thread.cpp", "kernel_exec_thread.o"),
                ("kernel/execution/registry.cpp", "kernel_exec_registry.o"),
                ("kernel/execution/context_switch_test.cpp", "kernel_context_switch_test.o"),
        ("kernel/execution/scheduler.cpp", "kernel_scheduler.o"),
                ("kernel/execution/scheduler_test.cpp", "kernel_scheduler_test.o"),
        ("kernel/execution/preemption_test.cpp", "kernel_preemption_test.o"),
        ("kernel/panic.cpp", "kernel_panic.o"),
        ("kernel/main.cpp", "kernel_main.o"),
    ]

    kernel_flags = [
        f"--target={CLANG_TARGET}",
        "-std=c++20",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-exceptions",
        "-fno-rtti",
        "-mno-red-zone",
        "-fno-stack-protector",
        "-mcmodel=kernel",
        "-mgeneral-regs-only",
        "-Wall",
        "-Wextra",
    ] + extra_defines

    objects = [entry_obj, stubs_obj, ctx_obj]
    for src_rel, obj_name in cpp_sources:
        src_path = REPO_ROOT / src_rel
        obj_path = BUILD_DIR / obj_name
        cmd = [tc.clang_cpp] + kernel_flags + ["-c", str(src_path), "-o", str(obj_path)]
        tc.run_cmd(cmd, f"Clang++ compilation of {src_rel}")
        objects.append(obj_path)

    # 3. Rust runtime
    rust_lib = BUILD_DIR / "libruntime_prototype.a"
    if not rust_lib.exists():
        rust_lib = build_rust_runtime(tc)
    objects.append(rust_lib)

    print(f"[+] Compiled {len(objects)} kernel objects.")
    return objects


def build_kernel_elf(tc: Toolchain, out_name="aryntra_kernel.elf", extra_defines=None):
    objects = build_kernel_objects(tc, extra_defines=extra_defines)
    print(f"[*] Linking bootable kernel binary (ld.lld -> higher-half ELF64: {out_name})...")
    linker_script = REPO_ROOT / "scripts" / "linker" / "kernel.ld"
    out_elf = BUILD_DIR / out_name

    cmd = [
        tc.ld_lld,
        "-m", "elf_x86_64",
        "-nostdlib",
        "-static",
        "-z", "max-page-size=0x1000",
        "-T", str(linker_script),
        "-o", str(out_elf),
    ] + [str(o) for o in objects]

    tc.run_cmd(cmd, "LLD kernel linking")
    print(f"[+] Bootable kernel artifact linked: {out_elf.name}")
    return out_elf


# --- Limine Cache & Asset Verification ---

def ensure_limine_assets(tc: Toolchain):
    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    for fname, expected_hash in PINNED_HASHES.items():
        dst = CACHE_DIR / fname
        need_download = True
        if dst.is_file():
            actual_hash = hashlib.sha256(dst.read_bytes()).hexdigest()
            if actual_hash == expected_hash:
                need_download = False
            else:
                print(f"[!] Hash mismatch for {fname}, re-fetching...")

        if need_download:
            url = f"{LIMINE_BASE_URL}/{fname}"
            print(f"[*] Fetching pinned Limine asset: {fname}...")
            urllib.request.urlretrieve(url, dst)
            actual_hash = hashlib.sha256(dst.read_bytes()).hexdigest()
            if actual_hash != expected_hash:
                print(f"[-] ERROR: SHA256 mismatch for {fname}!\nExpected: {expected_hash}\nActual:   {actual_hash}", file=sys.stderr)
                sys.exit(1)

    # Build or verify host installer binary
    if os.name == "nt":
        installer_exe = CACHE_DIR / "limine.exe"
        if not installer_exe.is_file():
            print("[-] ERROR: Windows limine.exe installer missing", file=sys.stderr)
            sys.exit(1)
        return installer_exe
    else:
        installer_bin = CACHE_DIR / "limine"
        if not installer_bin.is_file():
            print("[*] Compiling Linux host Limine installer (limine.c)...")
            cmd = [tc.clang_c, "-O2", "-std=c11", "-I", str(CACHE_DIR), str(CACHE_DIR / "limine.c"), "-o", str(installer_bin)]
            tc.run_cmd(cmd, "Limine host installer compilation")
            installer_bin.chmod(0o755)
        return installer_bin


# --- Disk Image Packaging ---

def build_disk_image(tc: Toolchain, kernel_elf_name="aryntra_kernel.elf", img_name="aryntra_os.img"):
    kernel_elf = BUILD_DIR / kernel_elf_name
    if not kernel_elf.is_file():
        kernel_elf = build_kernel_elf(tc, out_name=kernel_elf_name)

    installer = ensure_limine_assets(tc)
    limine_conf_src = REPO_ROOT / "boot" / "limine.conf"
    conf_bytes = limine_conf_src.read_bytes()
    kernel_bytes = kernel_elf.read_bytes()
    bios_sys_bytes = (CACHE_DIR / "limine-bios.sys").read_bytes()
    bootx64_bytes = (CACHE_DIR / "BOOTX64.EFI").read_bytes()

    img_path = BUILD_DIR / img_name
    print(f"[*] Packaging FAT16 bootable disk image: {img_path.name}...")

    files_to_embed = [
        ("limine.conf", conf_bytes),
        ("limine-bios.sys", bios_sys_bytes),
        ("boot/limine.conf", conf_bytes),
        ("boot/limine-bios.sys", bios_sys_bytes),
        ("boot/limine/limine.conf", conf_bytes),
        ("boot/limine/limine-bios.sys", bios_sys_bytes),
        ("boot/aryntra_kernel.elf", kernel_bytes),
        ("EFI/BOOT/BOOTX64.EFI", bootx64_bytes),
    ]

    TOTAL_BYTES = 64 * 1024 * 1024
    SECTOR_SIZE = 512
    TOTAL_SECTORS = TOTAL_BYTES // SECTOR_SIZE
    PARTITION_START_LBA = 2048
    PARTITION_SECTORS = TOTAL_SECTORS - PARTITION_START_LBA

    SECTORS_PER_CLUSTER = 4
    RESERVED_SECTORS = 8
    NUM_FATS = 2
    ROOT_DIR_ENTRIES = 512
    ROOT_DIR_SECTORS = (ROOT_DIR_ENTRIES * 32 + SECTOR_SIZE - 1) // SECTOR_SIZE
    FAT_SECTORS = 256
    DATA_START_SECTOR = RESERVED_SECTORS + (NUM_FATS * FAT_SECTORS) + ROOT_DIR_SECTORS

    disk = bytearray(TOTAL_BYTES)

    # 1. MBR
    part1 = struct.pack(
        "<BBBBBBBBII",
        0x80, 0x00, 0x02, 0x00, 0x0E, 0xFF, 0xFF, 0xFF,
        PARTITION_START_LBA, PARTITION_SECTORS
    )
    disk[0x1BE:0x1BE + 16] = part1
    disk[0x1FE:0x200] = b"\x55\xAA"

    # 2. VBR
    vbr_offset = PARTITION_START_LBA * SECTOR_SIZE
    vbr = bytearray(SECTOR_SIZE)
    vbr[0:3] = b"\xEB\x3C\x90"
    vbr[3:11] = b"ARYNTRA "
    struct.pack_into(
        "<HBHBHHBHHHII", vbr, 11,
        SECTOR_SIZE, SECTORS_PER_CLUSTER, RESERVED_SECTORS, NUM_FATS,
        ROOT_DIR_ENTRIES, 0, 0xF8, FAT_SECTORS, 32, 64,
        PARTITION_START_LBA, PARTITION_SECTORS
    )
    vbr[36] = 0x80
    vbr[38] = 0x29
    struct.pack_into("<I", vbr, 39, 0x13374242)
    vbr[43:54] = b"ARYNTRA OS "
    vbr[54:62] = b"FAT16   "
    vbr[0x1FE:0x200] = b"\x55\xAA"
    disk[vbr_offset:vbr_offset + SECTOR_SIZE] = vbr

    fat_offset_1 = vbr_offset + (RESERVED_SECTORS * SECTOR_SIZE)
    fat_offset_2 = fat_offset_1 + (FAT_SECTORS * SECTOR_SIZE)
    fat_data = bytearray(FAT_SECTORS * SECTOR_SIZE)
    struct.pack_into("<HH", fat_data, 0, 0xFFF8, 0xFFFF)

    root_dir_offset = vbr_offset + (RESERVED_SECTORS + NUM_FATS * FAT_SECTORS) * SECTOR_SIZE
    root_dir = bytearray(ROOT_DIR_SECTORS * SECTOR_SIZE)
    data_cluster_start_offset = vbr_offset + DATA_START_SECTOR * SECTOR_SIZE
    current_cluster = 2

    def compute_short_name(long_name, index=1):
        parts = long_name.split(".")
        base = parts[0].replace(" ", "").replace(".", "").upper()
        ext = parts[-1].replace(" ", "").replace(".", "").upper() if len(parts) > 1 else ""
        if len(base) > 8 or len(ext) > 3 or len(parts) > 2 or any(c.islower() for c in long_name):
            tag = f"~{index}"
            base = base[:8 - len(tag)] + tag
        return f"{base:<8.8}{ext:<3.3}".encode("ascii")

    def lfn_checksum(short_name_11bytes):
        val = 0
        for b in short_name_11bytes:
            val = (((val & 1) << 7) + (val >> 1) + b) & 0xFF
        return val

    def make_lfn_entries(long_name, short_name_11bytes):
        chk = lfn_checksum(short_name_11bytes)
        utf16 = long_name.encode("utf-16le") + b"\x00\x00"
        pad_len = (26 - (len(utf16) % 26)) % 26
        utf16 += b"\xFF" * pad_len
        num_entries = len(utf16) // 26
        entries = []
        for i in range(num_entries):
            seq = (i + 1)
            if i == num_entries - 1:
                seq |= 0x40
            block = utf16[i * 26 : (i + 1) * 26]
            e = bytearray(32)
            e[0] = seq
            e[1:11] = block[0:10]
            e[11] = 0x0F
            e[12] = 0x00
            e[13] = chk
            e[14:26] = block[10:22]
            e[26:28] = b"\x00\x00"
            e[28:32] = block[22:26]
            entries.append(e)
        entries.reverse()
        return entries

    def make_short_entry(short_name_11bytes, attr, first_cluster, file_size):
        entry = bytearray(32)
        entry[0:11] = short_name_11bytes
        entry[11] = attr
        struct.pack_into("<HHHHI", entry, 20, 0, 0, 0, first_cluster, file_size)
        return entry

    dirs = {}

    def get_or_create_dir(dir_path):
        nonlocal current_cluster
        if not dir_path:
            return None
        if dir_path in dirs:
            return dirs[dir_path]

        parent_path, _, self_name = dir_path.rpartition("/")
        parent_info = get_or_create_dir(parent_path)

        cluster = current_cluster
        current_cluster += 1
        struct.pack_into("<H", fat_data, cluster * 2, 0xFFFF)
        buf = bytearray(2048)

        parent_cluster = 0 if parent_info is None else parent_info["cluster"]
        buf[0:32] = make_short_entry(b".          ", 0x10, cluster, 0)
        buf[32:64] = make_short_entry(b"..         ", 0x10, parent_cluster, 0)
        dinfo = {"cluster": cluster, "buf": buf, "count": 2, "short_idx": 1}
        dirs[dir_path] = dinfo

        short_name = compute_short_name(self_name, dinfo["short_idx"])
        lfn_list = make_lfn_entries(self_name, short_name)
        if parent_info is None:
            add_to_root(lfn_list, short_name, 0x10, cluster, 0)
        else:
            add_to_dir(parent_info, lfn_list, short_name, 0x10, cluster, 0)
        return dinfo

    root_entries = []

    def add_to_root(lfn_list, short_name, attr, cluster, size):
        for l in lfn_list:
            root_entries.append(l)
        root_entries.append(make_short_entry(short_name, attr, cluster, size))

    def add_to_dir(dinfo, lfn_list, short_name, attr, cluster, size):
        for l in lfn_list:
            dinfo["buf"][dinfo["count"] * 32 : (dinfo["count"] + 1) * 32] = l
            dinfo["count"] += 1
        dinfo["buf"][dinfo["count"] * 32 : (dinfo["count"] + 1) * 32] = make_short_entry(short_name, attr, cluster, size)
        dinfo["count"] += 1

    short_index_tracker = {}
    for path, file_data in files_to_embed:
        parent_dir, _, file_name = path.rpartition("/")
        dinfo = get_or_create_dir(parent_dir)

        file_size = len(file_data)
        clusters_needed = max(1, math.ceil(file_size / (SECTORS_PER_CLUSTER * SECTOR_SIZE))) if file_size > 0 else 0
        file_start_cluster = current_cluster if clusters_needed > 0 else 0

        if clusters_needed > 0:
            for c in range(clusters_needed):
                c_num = current_cluster + c
                c_offset = data_cluster_start_offset + (c_num - 2) * (SECTORS_PER_CLUSTER * SECTOR_SIZE)
                chunk = file_data[c * 2048 : (c + 1) * 2048]
                disk[c_offset : c_offset + len(chunk)] = chunk
                next_c = 0xFFFF if c == (clusters_needed - 1) else (c_num + 1)
                struct.pack_into("<H", fat_data, c_num * 2, next_c)
            current_cluster += clusters_needed

        short_idx = short_index_tracker.get((parent_dir, file_name[:4].upper()), 1)
        short_index_tracker[(parent_dir, file_name[:4].upper())] = short_idx + 1
        short_name = compute_short_name(file_name, short_idx)
        lfn_list = make_lfn_entries(file_name, short_name)

        if dinfo is None:
            add_to_root(lfn_list, short_name, 0x20, file_start_cluster, file_size)
        else:
            add_to_dir(dinfo, lfn_list, short_name, 0x20, file_start_cluster, file_size)

    for idx, entry in enumerate(root_entries):
        root_dir[idx * 32 : (idx + 1) * 32] = entry

    for dname, dinfo in dirs.items():
        c_offset = data_cluster_start_offset + (dinfo["cluster"] - 2) * (SECTORS_PER_CLUSTER * SECTOR_SIZE)
        disk[c_offset : c_offset + len(dinfo["buf"])] = dinfo["buf"]

    disk[fat_offset_1 : fat_offset_1 + len(fat_data)] = fat_data
    disk[fat_offset_2 : fat_offset_2 + len(fat_data)] = fat_data
    disk[root_dir_offset : root_dir_offset + len(root_dir)] = root_dir

    img_path.write_bytes(disk)
    print(f"[+] Wrote base FAT16 image: {img_path.name} (64 MiB)")

    # 5. Run Limine BIOS installation
    print(f"[*] Installing Limine BIOS boot stage: {installer.name} bios-install {img_path.name}...")
    tc.run_cmd([str(installer), "bios-install", str(img_path)], "Limine bios-install")
    print(f"[+] Bootable disk image created successfully: {img_path.name}")
    return img_path


# --- Verification Targets ---

def verify_artifacts(tc: Toolchain):
    proto_elf = BUILD_DIR / "aryntra_prototype.elf"
    kernel_elf = BUILD_DIR / "aryntra_kernel.elf"

    if not proto_elf.exists():
        print(f"[-] Verification failed: {proto_elf.name} does not exist.", file=sys.stderr)
        sys.exit(1)

    print(f"[*] Verifying prototype artifact integrity: {proto_elf.name}...")
    with open(proto_elf, "rb") as f:
        magic = f.read(4)
        if magic != b"\x7fELF":
            print("[-] FAILED: Prototype file does not have valid ELF magic header!", file=sys.stderr)
            sys.exit(1)
        ei_class = f.read(1)
        if ei_class != b"\x02":
            print("[-] FAILED: Prototype ELF is not 64-bit class!", file=sys.stderr)
            sys.exit(1)
    print("[+] Prototype ELF Magic bytes verified: 64-bit ELF format (7F 45 4C 46, Class 2)")

    if kernel_elf.exists():
        print(f"[*] Verifying bootable kernel artifact: {kernel_elf.name}...")
        with open(kernel_elf, "rb") as f:
            magic = f.read(4)
            if magic != b"\x7fELF":
                print("[-] FAILED: Kernel file does not have valid ELF magic header!", file=sys.stderr)
                sys.exit(1)
            ei_class = f.read(1)
            if ei_class != b"\x02":
                print("[-] FAILED: Kernel ELF is not 64-bit class!", file=sys.stderr)
                sys.exit(1)
        print("[+] Kernel ELF Magic bytes verified: 64-bit ELF format (7F 45 4C 46, Class 2)")

    print("[+] All artifact verification checks PASSED successfully.")


REQUIRED_BOOT_MARKERS = [
    "[INIT] Early diagnostics initialized",
    "[KERNEL] Entry point reached",
    "[KERNEL] Architecture: x86_64",
    "[BOOT] Bootloader handoff received",
    "[BOOT] Bootloader: Limine",
    "[BOOT] Boot information located",
    "[BOOT] Boot information validated",
    "[INIT] Kernel initialization started",
    "[INIT] Kernel initialization completed",
    "[PMM] Physical memory manager initialized",
    "[PMM] Allocator integrity verified",
    "[VMM] Existing paging environment inspected",
    "[VMM] Mapping integrity verified",
    "[HEAP] Kernel heap initialization started",
    "[HEAP] Backing pages acquired",
    "[HEAP] Virtual mapping established",
    "[HEAP] Free-list allocator initialized",
    "[HEAP] Backing provider self-test passed",
    "[HEAP] Allocator self-tests passed",
    "[HEAP] Dynamic allocation demonstration verified",
    "[STATUS] Aryntra kernel heap operational",
    "[GDT] GDT loaded successfully",
    "[TSS] Double-fault IST stack configured",
    "[TSS] Task Register loaded successfully",
    "[IDT] CPU exception handlers installed: 0-31",
    "[IDT] 256 descriptor gates populated",
    "[IDT] IDTR loaded successfully",
    "[EXCEPTION] Exception infrastructure initialized",
    "[STATUS] Aryntra memory management operational",
            "[STATUS] Aryntra CPU descriptor subsystem operational",
        "[EXECMGR] Execution management initialization started",
        "[EXECMGR] Task creation verified",
        "[EXECMGR] Thread creation with dynamic stack verified",
        "[EXECMGR] Stack bounds and 16-byte alignment verified",
        "[EXECMGR] Thread-to-task ownership validated",
        "[EXECMGR] Valid lifecycle state transitions verified",
        "[EXECMGR] Invalid lifecycle transitions rejected",
        "[EXECMGR] Transactional creation rollback on failure verified",
        "[EXECMGR] Repeated create/destroy cycle stress test passed",
        "[STATUS] Aryntra execution foundation operational",
    "[STATUS] System halted safely",
]


def run_boot_verification(tc: Toolchain, timeout_seconds=15):
    img_path = BUILD_DIR / "aryntra_os.img"
    if not img_path.is_file():
        img_path = build_disk_image(tc)

    serial_log = BUILD_DIR / "serial.log"
    if serial_log.exists():
        serial_log.unlink()

    print(f"[*] Executing automated boot verification in QEMU ({tc.qemu})...")
    qemu_cmd = [
        tc.qemu,
        "-cpu", "max",
        "-m", "256M",
        "-drive", f"file={img_path},format=raw,if=ide",
        "-serial", f"file:{serial_log}",
        "-display", "none",
        "-no-reboot",
        "-no-shutdown",
    ]

    proc = subprocess.Popen(qemu_cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(timeout_seconds)

    if proc.poll() is None:
        proc.kill()
        proc.wait()

    if not serial_log.is_file():
        print("[-] Verification FAILED: QEMU did not produce serial.log output!", file=sys.stderr)
        sys.exit(1)

    output = serial_log.read_text(encoding="utf-8", errors="replace")
    print("\n" + "=" * 40)
    print("      CAPTURED SERIAL OUTPUT")
    print("=" * 40)
    print(output.strip())
    print("=" * 40 + "\n")

    missing = [m for m in REQUIRED_BOOT_MARKERS if m not in output]
    if missing:
        print(f"[-] Verification FAILED: Missing expected execution markers:", file=sys.stderr)
        for m in missing:
            print(f"    [-] {m}", file=sys.stderr)
        sys.exit(1)

    print("[+] All boot verification markers DETECTED and VALIDATED successfully.")


# ---------------------------------------------------------------------------
# MS-02.2: UEFI (OVMF) firmware discovery and boot verification
# ---------------------------------------------------------------------------
def find_ovmf_firmware(tc: Toolchain):
    env_code = os.environ.get("ARYNTRA_OVMF_CODE")
    env_vars = os.environ.get("ARYNTRA_OVMF_VARS")
    if env_code or env_vars:
        if not (env_code and env_vars):
            print("[-] ERROR: ARYNTRA_OVMF_CODE and ARYNTRA_OVMF_VARS must be set together.", file=sys.stderr)
            sys.exit(2)
        code_fd, vars_fd = Path(env_code), Path(env_vars)
        if code_fd.is_file() and vars_fd.is_file():
            print(f"[*] OVMF firmware code (environment override): {code_fd}")
            print(f"[*] OVMF variable-store template (environment override): {vars_fd}")
            return code_fd, vars_fd
        print(f"[-] ERROR: OVMF firmware override not found: {code_fd} / {vars_fd}", file=sys.stderr)
        sys.exit(2)
    candidates = []
    if os.name == "nt":
        qemu_dirs = [Path(tc.qemu).resolve().parent, Path(r"C:\Program Files\qemu")]
        for qemu_dir in qemu_dirs:
            share = qemu_dir / "share"
            candidates += [
                (share / "edk2-x86_64-code.fd", share / "edk2-i386-vars.fd"),
                (share / "OVMF_CODE.fd", share / "OVMF_VARS.fd"),
            ]
    else:
        candidates += [
            (Path("/usr/share/OVMF/OVMF_CODE_4M.fd"), Path("/usr/share/OVMF/OVMF_VARS_4M.fd")),
            (Path("/usr/share/OVMF/OVMF_CODE.fd"), Path("/usr/share/OVMF/OVMF_VARS.fd")),
            (Path("/usr/share/ovmf/OVMF_CODE_4M.fd"), Path("/usr/share/ovmf/OVMF_VARS_4M.fd")),
            (Path("/usr/share/ovmf/OVMF_CODE.fd"), Path("/usr/share/ovmf/OVMF_VARS.fd")),
            (Path("/usr/share/qemu/OVMF_CODE.fd"), Path("/usr/share/qemu/OVMF_VARS.fd")),
            (Path("/usr/share/edk2-x86_64-code.fd"), Path("/usr/share/edk2-i386-vars.fd")),
        ]
    for code_fd, vars_fd in candidates:
        if code_fd.is_file() and vars_fd.is_file():
            print(f"[*] OVMF firmware code: {code_fd}")
            print(f"[*] OVMF variable-store template: {vars_fd}")
            return code_fd, vars_fd
    print("[-] ERROR: UEFI verification requested but no OVMF/EDK2 x86_64 firmware was found on this host.", file=sys.stderr)
    for code_fd, vars_fd in candidates:
        print(f"    [-] Checked: {code_fd} | {vars_fd}", file=sys.stderr)
    sys.exit(2)


def run_uefi_verification(tc: Toolchain, timeout_seconds=120):
    img_path = BUILD_DIR / "aryntra_os.img"
    if not img_path.is_file():
        img_path = build_disk_image(tc)
    if not (CACHE_DIR / "BOOTX64.EFI").is_file():
        print("[-] ERROR: Limine EFI executable (BOOTX64.EFI) is missing from the asset cache.", file=sys.stderr)
        sys.exit(1)
    code_fd, vars_fd = find_ovmf_firmware(tc)
    vars_copy = BUILD_DIR / "ovmf_vars.fd"
    shutil.copyfile(vars_fd, vars_copy)
    serial_log = BUILD_DIR / "serial_uefi.log"
    if serial_log.exists():
        serial_log.unlink()
    print(f"[*] Executing automated UEFI boot verification in QEMU ({tc.qemu}) with OVMF...")
    qemu_cmd = [
        tc.qemu,
        "-cpu", "max",
        "-m", "256M",
        "-drive", f"if=pflash,format=raw,readonly=on,file={code_fd}",
        "-drive", f"if=pflash,format=raw,file={vars_copy}",
        "-drive", f"file={img_path},format=raw,if=ide",
        "-serial", f"file:{serial_log}",
        "-display", "none",
        "-no-reboot",
        "-no-shutdown",
    ]
    try:
        proc = subprocess.Popen(qemu_cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except OSError as exc:
        print(f"[-] ERROR: Failed to launch QEMU for UEFI verification: {exc}", file=sys.stderr)
        sys.exit(1)
    halted = False
    deadline = time.time() + timeout_seconds
    while time.time() < deadline:
        if proc.poll() is not None:
            break
        if serial_log.is_file() and serial_log.stat().st_size > 0:
            text = serial_log.read_text(encoding="utf-8", errors="replace")
            if "[STATUS] System halted safely" in text:
                halted = True
                break
        time.sleep(0.25)
    qemu_self_exit = proc.poll() is not None
    if not qemu_self_exit:
        proc.kill()
    stdout, stderr = proc.communicate()
    if not serial_log.is_file():
        print("[-] FAILED (firmware): QEMU produced no serial output under UEFI.", file=sys.stderr)
        sys.exit(1)
    output = serial_log.read_text(encoding="utf-8", errors="replace")
    print("\n" + "=" * 40)
    print("      CAPTURED SERIAL OUTPUT (UEFI / OVMF)")
    print("=" * 40)
    print(output.strip())
    print("=" * 40 + "\n")
    if not halted:
        print(f"[-] FAILED: UEFI boot did not reach safe halt.", file=sys.stderr)
        sys.exit(1)

    missing = [m for m in REQUIRED_BOOT_MARKERS if m not in output]
    if missing:
        print("[-] Verification FAILED: Missing expected execution markers:", file=sys.stderr)
        for m in missing:
            print(f"    [-] {m}", file=sys.stderr)
        sys.exit(1)
    print("[+] All UEFI boot verification markers DETECTED and VALIDATED successfully.")


# ---------------------------------------------------------------------------
# MS-02.4: Controlled CPU Exception Verification (#PF Triage)
# ---------------------------------------------------------------------------
def run_exception_verification(tc: Toolchain, timeout_seconds=5):
    print("\n" + "=" * 60)
    print("   MS-02.4 CONTROLLED PAGE FAULT (#PF) VERIFICATION SUITE")
    print("=" * 60)

    # 1. Build test kernel ELF with ARYNTRA_TEST_PAGE_FAULT defined
    pf_elf = build_kernel_elf(tc, out_name="aryntra_kernel_pf_test.elf", extra_defines=["-DARYNTRA_TEST_PAGE_FAULT"])

    # 2. Package test disk image
    pf_img = build_disk_image(tc, kernel_elf_name="aryntra_kernel_pf_test.elf", img_name="aryntra_pf_test.img")

    # 3. Run QEMU with serial capture
    pf_serial = BUILD_DIR / "serial_pf_test.log"
    if pf_serial.exists():
        pf_serial.unlink()

    print(f"[*] Booting controlled exception test image in QEMU ({tc.qemu})...")
    qemu_cmd = [
        tc.qemu,
        "-cpu", "max",
        "-m", "256M",
        "-drive", f"file={pf_img},format=raw,if=ide",
        "-serial", f"file:{pf_serial}",
        "-display", "none",
        "-no-reboot",
        "-no-shutdown",
    ]

    proc = subprocess.Popen(qemu_cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(timeout_seconds)

    if proc.poll() is None:
        proc.kill()
        proc.wait()

    if not pf_serial.is_file():
        print("[-] Exception Verification FAILED: No serial output produced!", file=sys.stderr)
        sys.exit(1)

    output = pf_serial.read_text(encoding="utf-8", errors="replace")
    print("\n" + "=" * 40)
    print("   CAPTURED SERIAL OUTPUT (EXCEPTION TEST)")
    print("=" * 40)
    print(output.strip())
    print("=" * 40 + "\n")

    required_pf_markers = [
        "[EXCEPTION] Page Fault (#PF)",
        "[EXCEPTION] Vector: 14",
        "[EXCEPTION] Fault Address (CR2): 0xFFFFDEADBEEF0000",
        "[EXCEPTION] Cause: Non-present page",
        "[EXCEPTION] Access: Write",
        "[EXCEPTION] Privilege: Supervisor",
        "[EXCEPTION] Register State:",
        "[PANIC] Critical early kernel failure detected",
        "[PANIC] Stage: EXCEPTION",
        "[PANIC] Reason: Fatal CPU exception",
        "[STATUS] System halted safely (failure state)",
    ]

    missing = [m for m in required_pf_markers if m not in output]
    if missing:
        print("[-] Exception Verification FAILED: Missing required fault triage markers:", file=sys.stderr)
        for m in missing:
            print(f"    [-] {m}", file=sys.stderr)
        sys.exit(1)

    print("[+] All controlled Page Fault diagnostics DETECTED and VERIFIED successfully.")
    print("[+] Architectural state, CR2, error code, and deterministic halt confirmed.")


# ---------------------------------------------------------------------------
# MS-03.4: Controlled Kernel Stack Guard Page Fault (#PF) Verification
# ---------------------------------------------------------------------------



def run_preemption_verification(tc: Toolchain, timeout_seconds=15):
    print("\n" + "=" * 60)
    print("   MS-04 TIMER-DRIVEN PREEMPTION VERIFICATION SUITE")
    print("=" * 60)

    # 1. Build test kernel ELF with ARYNTRA_TEST_PREEMPTION defined
    preempt_elf = build_kernel_elf(tc, out_name="aryntra_kernel_preempt_test.elf", extra_defines=["-DARYNTRA_TEST_PREEMPTION"])

    # 2. Package test disk image
    preempt_img = build_disk_image(tc, kernel_elf_name="aryntra_kernel_preempt_test.elf", img_name="aryntra_preempt_test.img")

    serial_log = BUILD_DIR / "serial_preempt_test.log"
    if serial_log.exists():
        serial_log.unlink()

    print(f"[*] Running preemption test in QEMU ({tc.qemu})...")
    qemu_cmd = [
        tc.qemu,
        "-M", "q35",
        "-cpu", "qemu64",
        "-m", "512M",
        "-drive", f"file={preempt_img},format=raw,if=ide",
        "-serial", f"file:{serial_log}",
        "-display", "none",
        "-no-reboot",
        "-no-shutdown"
    ]

    proc = subprocess.Popen(qemu_cmd)
    t0 = time.time()
    passed = False
    log_content = ""

    try:
        while time.time() - t0 < timeout_seconds:
            if serial_log.exists():
                try:
                    log_content = serial_log.read_text(encoding="utf-8", errors="replace")
                except Exception:
                    pass

                if "[+] PASS: MS-04 PREEMPTIVE SCHEDULING VERIFIED" in log_content:
                    passed = True
                    break
                if "[-] FAIL:" in log_content or "PANIC" in log_content:
                    break
            time.sleep(0.2)
    finally:
        proc.kill()
        proc.wait()

    print("\n" + "=" * 60)
    print("--- QEMU Serial Console Capture (Preemption Test) ---")
    print("=" * 60)
    print(log_content.strip())
    print("=" * 60)

    if passed:
        print("[+] SUCCESS: Timer-Driven Preemption Verification PASSED (100% matched)")
    else:
        print("[-] FAILURE: Timer-Driven Preemption Verification FAILED or timed out", file=sys.stderr)
        sys.exit(1)

def run_scheduler_verification(tc: Toolchain, timeout_seconds=15):
    print("\n" + "=" * 60)
    print("   MS-04 ROUND-ROBIN SCHEDULER VERIFICATION SUITE")
    print("=" * 60)

    # 1. Build test kernel ELF with ARYNTRA_TEST_SCHEDULER defined
    sched_elf = build_kernel_elf(tc, out_name="aryntra_kernel_sched_test.elf", extra_defines=["-DARYNTRA_TEST_SCHEDULER"])

    # 2. Package test disk image
    sched_img = build_disk_image(tc, kernel_elf_name="aryntra_kernel_sched_test.elf", img_name="aryntra_sched_test.img")

    serial_log = BUILD_DIR / "serial_sched_test.log"
    if serial_log.exists():
        serial_log.unlink()

    print(f"[*] Running scheduler test in QEMU ({tc.qemu})...")
    qemu_cmd = [
        tc.qemu,
        "-M", "q35",
        "-cpu", "qemu64",
        "-m", "512M",
        "-drive", f"file={sched_img},format=raw,if=ide",
        "-serial", f"file:{serial_log}",
        "-display", "none",
        "-no-reboot",
        "-no-shutdown"
    ]

    proc = subprocess.Popen(qemu_cmd)
    t0 = time.time()
    passed = False
    log_content = ""

    try:
        while time.time() - t0 < timeout_seconds:
            if serial_log.exists():
                try:
                    log_content = serial_log.read_text(encoding="utf-8", errors="replace")
                except Exception:
                    pass

                if "[+] PASS: MS-04 ROUND-ROBIN SCHEDULER VERIFIED" in log_content:
                    passed = True
                    break
                if "[-] FAIL:" in log_content or "PANIC" in log_content:
                    break
            time.sleep(0.2)
    finally:
        proc.kill()
        proc.wait()

    print("\n" + "=" * 60)
    print("--- QEMU Serial Console Capture (Scheduler Test) ---")
    print("=" * 60)
    print(log_content.strip())
    print("=" * 60)

    if passed:
        print("[+] SUCCESS: Round-Robin Scheduler Verification PASSED (100% matched)")
    else:
        print("[-] FAILURE: Round-Robin Scheduler Verification FAILED or timed out", file=sys.stderr)
        sys.exit(1)

def run_context_switch_verification(tc: Toolchain, timeout_seconds=15):
    print("\n" + "=" * 60)
    print("   MS-04 COOPERATIVE CONTEXT SWITCH VERIFICATION SUITE")
    print("=" * 60)

    # 1. Build test kernel ELF with ARYNTRA_TEST_CONTEXT_SWITCH defined
    cs_elf = build_kernel_elf(tc, out_name="aryntra_kernel_cs_test.elf", extra_defines=["-DARYNTRA_TEST_CONTEXT_SWITCH"])

    # 2. Package test disk image
    cs_img = build_disk_image(tc, kernel_elf_name="aryntra_kernel_cs_test.elf", img_name="aryntra_cs_test.img")

    serial_log = BUILD_DIR / "serial_cs_test.log"
    if serial_log.exists():
        serial_log.unlink()

    print(f"[*] Running context switch test in QEMU ({tc.qemu})...")
    qemu_cmd = [
        tc.qemu,
        "-M", "q35",
        "-cpu", "qemu64",
        "-m", "512M",
        "-drive", f"file={cs_img},format=raw,if=ide",
        "-serial", f"file:{serial_log}",
        "-display", "none",
        "-no-reboot",
        "-no-shutdown"
    ]

    proc = subprocess.Popen(qemu_cmd)
    t0 = time.time()
    passed = False
    log_content = ""

    try:
        while time.time() - t0 < timeout_seconds:
            if serial_log.exists():
                try:
                    log_content = serial_log.read_text(encoding="utf-8", errors="replace")
                except Exception:
                    pass

                if "[+] PASS: MS-04 COOPERATIVE CONTEXT SWITCH VERIFIED" in log_content:
                    passed = True
                    break
                if "[-] FAIL:" in log_content or "PANIC" in log_content:
                    break
            time.sleep(0.2)
    finally:
        proc.kill()
        proc.wait()

    print("\n" + "=" * 60)
    print("--- QEMU Serial Console Capture (Context Switch Test) ---")
    print("=" * 60)
    print(log_content.strip())
    print("=" * 60)

    if passed:
        print("[+] SUCCESS: Cooperative Context Switch Verification PASSED (100% matched)")
    else:
        print("[-] FAILURE: Context Switch Verification FAILED or timed out", file=sys.stderr)
        sys.exit(1)

def run_stack_guard_verification(tc: Toolchain, timeout_seconds=15):
    print("\n" + "=" * 60)
    print("   MS-03.4 CONTROLLED STACK GUARD (#PF) VERIFICATION SUITE")
    print("=" * 60)

    # 1. Build test kernel ELF with ARYNTRA_TEST_STACK_GUARD defined
    sg_elf = build_kernel_elf(tc, out_name="aryntra_kernel_sg_test.elf", extra_defines=["-DARYNTRA_TEST_STACK_GUARD"])

    # 2. Package test disk image
    sg_img = build_disk_image(tc, kernel_elf_name="aryntra_kernel_sg_test.elf", img_name="aryntra_sg_test.img")

    # 3. Run QEMU with serial capture
    sg_serial = BUILD_DIR / "serial_sg_test.log"
    if sg_serial.exists():
        sg_serial.unlink()

    print(f"[*] Booting controlled stack guard test image in QEMU ({tc.qemu})...")
    qemu_cmd = [
        tc.qemu,
        "-cpu", "max",
        "-m", "256M",
        "-drive", f"file={sg_img},format=raw,if=ide",
        "-serial", f"file:{sg_serial}",
        "-display", "none",
        "-no-reboot",
        "-no-shutdown",
    ]

    proc = subprocess.Popen(qemu_cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(timeout_seconds)
    if proc.poll() is None:
        proc.kill()
        proc.wait()

    if not sg_serial.is_file():
        print("[-] Stack Guard Verification FAILED: No serial output produced!", file=sys.stderr)
        sys.exit(1)

    output = sg_serial.read_text(encoding="utf-8", errors="replace")
    print("\n" + "=" * 40)
    print("   CAPTURED SERIAL OUTPUT (STACK GUARD TEST)")
    print("=" * 40)
    print(output.strip())
    print("=" * 40 + "\n")

    required_sg_markers = [
        "[EXCEPTION] Page Fault (#PF)",
        "[EXCEPTION] Vector: 14",
        "[EXCEPTION] Fault Address (CR2): 0xFFFFB00000000FF8",
        "[FAULT] TYPE=KERNEL_STACK_GUARD",
        "[FAULT] ADDRESS=0xFFFFB00000000FF8",
        "[STACK] THREAD_ID=0",
        "[STACK] SLOT=0",
        "[STACK] GUARD_VIOLATION=CONFIRMED",
        "[EXCEPTION] Cause: Non-present page",
        "[EXCEPTION] Access: Write",
        "[EXCEPTION] Privilege: Supervisor",
        "[PANIC] Critical early kernel failure detected",
        "[PANIC] Stage: EXCEPTION",
        "[PANIC] Reason: Fatal CPU exception",
        "[STATUS] System halted safely (failure state)",
    ]

    missing = [m for m in required_sg_markers if m not in output]
    if missing:
        print("[-] Stack Guard Verification FAILED: Missing required triage markers:", file=sys.stderr)
        for m in missing:
            print(f"    [-] {m}", file=sys.stderr)
        sys.exit(1)

    print("[+] All controlled Stack Guard Page Fault diagnostics DETECTED and VERIFIED successfully.")
    print("[+] Guard page boundary, slot attribution, thread ownership, and halt confirmed.")

def run_qemu_uefi_interactive(tc: Toolchain):
    img_path = BUILD_DIR / "aryntra_os.img"
    if not img_path.is_file():
        img_path = build_disk_image(tc)
    code_fd, vars_fd = find_ovmf_firmware(tc)
    vars_copy = BUILD_DIR / "ovmf_vars.fd"
    shutil.copyfile(vars_fd, vars_copy)
    print("[*] Launching interactive QEMU session with OVMF (UEFI) firmware...")
    subprocess.run([
        tc.qemu,
        "-cpu", "max",
        "-m", "256M",
        "-drive", f"if=pflash,format=raw,readonly=on,file={code_fd}",
        "-drive", f"if=pflash,format=raw,file={vars_copy}",
        "-drive", f"file={img_path},format=raw,if=ide",
        "-serial", "stdio",
        "-no-reboot",
    ])


def run_qemu_interactive(tc: Toolchain, debug=False):
    img_path = BUILD_DIR / "aryntra_os.img"
    if not img_path.is_file():
        img_path = build_disk_image(tc)

    cmd = [
        tc.qemu,
        "-cpu", "max",
        "-m", "256M",
        "-drive", f"file={img_path},format=raw,if=ide",
        "-serial", "stdio",
        "-no-reboot",
    ]
    if debug:
        print("[*] Launching QEMU in DEBUG mode (GDB server listening on tcp::1234, CPU halted at entry)...")
        cmd += ["-s", "-S"]
    else:
        print("[*] Launching interactive QEMU session...")

    subprocess.run(cmd)


def main():
    parser = argparse.ArgumentParser(description="Aryntra OS Build & Verification Orchestration Engine (MS-02.1 - MS-02.4)")
    parser.add_argument(
        "--target",
        choices=["all", "asm", "cpp", "rust", "link", "kernel", "image", "verify", "boot-verify", "uefi-verify", "exception-verify", "stack-guard-verify", "context-switch-verify", "scheduler-verify", "preemption-verify", "run", "run-uefi", "debug", "clean"],
        default="all",
        help="Target subsystem to build or execute",
    )
    parser.add_argument("--verbose", "-v", action="store_true", help="Enable verbose execution output")
    args = parser.parse_args()

    tc = Toolchain(verbose=args.verbose)

    if args.target == "clean":
        build_clean()
    elif args.target == "asm":
        build_asm_prototype(tc)
    elif args.target == "cpp":
        build_cpp_prototype(tc)
    elif args.target == "rust":
        build_rust_runtime(tc)
    elif args.target == "link":
        build_link_prototype(tc)
    elif args.target == "kernel":
        build_kernel_elf(tc)
    elif args.target == "image":
        build_disk_image(tc)
    elif args.target == "verify":
        verify_artifacts(tc)
    elif args.target == "boot-verify":
        run_boot_verification(tc)
    elif args.target == "uefi-verify":
        run_uefi_verification(tc)
    elif args.target == "exception-verify":
        run_exception_verification(tc)
    elif args.target == "preemption-verify":
        run_preemption_verification(tc)
    elif args.target == "scheduler-verify":
        run_scheduler_verification(tc)
    elif args.target == "context-switch-verify":
        run_context_switch_verification(tc)
    elif args.target == "stack-guard-verify":
        run_stack_guard_verification(tc)
    elif args.target == "run-uefi":
        run_qemu_uefi_interactive(tc)
    elif args.target == "run":
        run_qemu_interactive(tc, debug=False)
    elif args.target == "debug":
        run_qemu_interactive(tc, debug=True)
    elif args.target == "all":
        build_clean()
        build_asm_prototype(tc)
        build_cpp_prototype(tc)
        build_rust_runtime(tc)
        build_link_prototype(tc)
        build_kernel_elf(tc)
        build_disk_image(tc)
        verify_artifacts(tc)
        run_boot_verification(tc)
        run_uefi_verification(tc)
        run_exception_verification(tc)
        run_stack_guard_verification(tc)


if __name__ == "__main__":
    main()




