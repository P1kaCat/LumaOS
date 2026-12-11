# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the real PCI configuration helpers (Phase 7f.2): BAR size decoding
and bounded capability / extended capability walks over synthetic images.

Run from the repository root: python3 tests/test_pci.py
Only Clang/LLD and Python's standard library are required.
"""
import ctypes as C
from pathlib import Path
import os
import random
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / 'tests'
OUT.mkdir(parents=True, exist_ok=True)
lib_path = OUT / ('pcicfg.dll' if os.name == 'nt' else 'pcicfg.so')
command = ['clang', '-ffreestanding', '-fno-stack-protector', '-O2',
           '-Wall', '-Wextra', '-Werror', '-shared', '-nostdlib',
           str(ROOT / 'kernel/pcicfg.c'), '-o', str(lib_path)]
if os.name == 'nt':
    command += ['-fuse-ld=lld', '-Wl,/noentry', '-Wl,/export:pcicfg_bar_size',
                '-Wl,/export:pcicfg_find_cap', '-Wl,/export:pcicfg_find_ext_cap',
                '-Wl,/export:pcicfg_count_ext_caps']
else:
    command += ['-fPIC']
subprocess.run(command, check=True)
lib = C.CDLL(str(lib_path))
lib.pcicfg_bar_size.argtypes = [C.c_uint32, C.c_uint32, C.c_int, C.c_int]
lib.pcicfg_bar_size.restype = C.c_uint64
lib.pcicfg_find_cap.argtypes = [C.c_void_p, C.c_uint8]
lib.pcicfg_find_ext_cap.argtypes = [C.c_void_p, C.c_uint16]
lib.pcicfg_count_ext_caps.argtypes = [C.c_void_p]
size = lib.pcicfg_bar_size

# BAR sizes, as read back after writing all ones.
assert size(0xFFFE0000, 0, 0, 0) == 0x20000             # 128 KiB 32-bit memory
assert size(0xFF000008, 0, 0, 0) == 0x1000000           # 16 MiB prefetchable
assert size(0xFFFFC004, 0xFFFFFFFF, 0, 1) == 0x4000     # 16 KiB 64-bit
assert size(0x00000004, 0xFFFFFFF0, 0, 1) == 0x1000000000  # 64 GiB 64-bit (all size bits high)
assert size(0xFFFFFFC1, 0, 1, 0) == 0x40                # 64-byte I/O
assert size(0x0000FFE1, 0, 1, 0) == 0x20                # I/O decoding 16 bits only
assert size(0, 0, 0, 0) == 0 and size(0, 0, 0, 1) == 0 and size(1, 0, 1, 0) == 0
for bits in range(4, 32):
    assert size((0xFFFFFFFF << bits) & 0xFFFFFFFF, 0, 0, 0) == 1 << bits
for bits in range(4, 64):
    m = (0xFFFFFFFFFFFFFFFF << bits) & 0xFFFFFFFFFFFFFFFF
    assert size(m & 0xFFFFFFFF | 4, m >> 32, 0, 1) == 1 << bits


def image(size_bytes):
    return (C.c_uint8 * size_bytes)()


def with_caps(chain, status=True):
    cfg = image(256)
    if status:
        cfg[0x06] = 0x10
    cfg[0x34] = chain[0][0] if chain else 0
    for k, (off, cid) in enumerate(chain):
        cfg[off] = cid
        cfg[off + 1] = chain[k + 1][0] if k + 1 < len(chain) else 0
    return cfg


cfg = with_caps([(0x40, 0x01), (0x50, 0x05), (0x70, 0x10), (0x90, 0x11)])
assert lib.pcicfg_find_cap(cfg, 0x05) == 0x50
assert lib.pcicfg_find_cap(cfg, 0x10) == 0x70
assert lib.pcicfg_find_cap(cfg, 0x11) == 0x90
assert lib.pcicfg_find_cap(cfg, 0x09) == 0
assert lib.pcicfg_find_cap(with_caps([(0x40, 0x11)], status=False), 0x11) == 0
loop = with_caps([(0x40, 0x01), (0x50, 0x05)])
loop[0x51] = 0x40  # cycle back to the first capability
assert lib.pcicfg_find_cap(loop, 0x11) == 0
bad = with_caps([(0x40, 0x01)])
bad[0x41] = 0x20  # pointer into the standard header
assert lib.pcicfg_find_cap(bad, 0x05) == 0
assert lib.pcicfg_find_cap(None, 0x05) == 0


def with_ext(chain):
    cfg = image(4096)
    for k, (off, cid) in enumerate(chain):
        nxt = chain[k + 1][0] if k + 1 < len(chain) else 0
        struct.pack_into('<I', cfg, off, cid | (1 << 16) | (nxt << 20))
    return cfg


ext = with_ext([(0x100, 0x0001), (0x148, 0x0003), (0x200, 0x0018)])
assert lib.pcicfg_find_ext_cap(ext, 0x0003) == 0x148
assert lib.pcicfg_find_ext_cap(ext, 0x0018) == 0x200
assert lib.pcicfg_find_ext_cap(ext, 0x000B) == 0
assert lib.pcicfg_count_ext_caps(ext) == 3
assert lib.pcicfg_count_ext_caps(image(4096)) == 0
cycle = with_ext([(0x100, 0x0001), (0x180, 0x0002)])
struct.pack_into('<I', cycle, 0x180, 0x0002 | (1 << 16) | (0x100 << 20))
assert lib.pcicfg_find_ext_cap(cycle, 0x0007) == 0 and lib.pcicfg_count_ext_caps(cycle) <= 960
ones = image(4096)
struct.pack_into('<I', ones, 0x100, 0xFFFFFFFF)
assert lib.pcicfg_count_ext_caps(ones) == 0

# Randomized chains: found offsets must match a reference walk.
rng = random.Random(72)
for _ in range(2000):
    offsets = sorted(rng.sample(range(0x40, 0x100, 4), rng.randint(0, 12)))
    rng.shuffle(offsets)
    chain = [(off, rng.choice((1, 5, 9, 0x10, 0x11, 0x12))) for off in offsets]
    cfg = with_caps(chain)
    for cid in (5, 0x10, 0x11, 0x13):
        expect = next((off for off, c in chain if c == cid), 0)
        assert lib.pcicfg_find_cap(cfg, cid) == expect, (chain, cid)

print('PASS: BAR size decoding, capability and extended capability walks (loops, bad pointers, 2000 random chains)')
