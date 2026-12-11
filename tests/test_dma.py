# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the real contiguous-page search used by the DMA allocator (Phase 7f.1).

Run from the repository root: python3 tests/test_dma.py
Only Clang/LLD and Python's standard library are required.
"""
import ctypes as C
from pathlib import Path
import os
import random
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / 'tests'
OUT.mkdir(parents=True, exist_ok=True)
lib_path = OUT / ('pagerun.dll' if os.name == 'nt' else 'pagerun.so')
command = ['clang', '-ffreestanding', '-fno-stack-protector', '-O2',
           '-Wall', '-Wextra', '-Werror', '-shared', '-nostdlib',
           str(ROOT / 'kernel/pagerun.c'), '-o', str(lib_path)]
if os.name == 'nt':
    command += ['-fuse-ld=lld', '-Wl,/noentry', '-Wl,/export:pagerun_find']
else:
    command += ['-fPIC']
subprocess.run(command, check=True)
lib = C.CDLL(str(lib_path))
lib.pagerun_find.argtypes = [C.c_void_p, C.c_uint64, C.c_uint64, C.c_uint64, C.c_uint64]
lib.pagerun_find.restype = C.c_int64


def bitmap(used, nbits):
    data = (C.c_uint8 * ((nbits + 7) // 8 + 2))()
    data[0] = data[-1] = 0xA5  # guards around the bitmap
    for i in used:
        data[1 + i // 8] |= 1 << (i % 8)
    return data


def find(data, nbits, first, count, align):
    return lib.pagerun_find(C.addressof(data) + 1, nbits, first, count, align)


def reference(used, nbits, first, count, align):
    i = (first + align - 1) // align * align
    while i + count <= nbits:
        if not any(j in used for j in range(i, i + count)):
            return i
        i += align
    return -1


# Hand-written cases.
b = bitmap({0, 1, 5}, 64)
assert find(b, 64, 0, 3, 1) == 2
assert find(b, 64, 0, 4, 1) == 6
assert find(b, 64, 1, 4, 4) == 8
assert find(b, 64, 0, 16, 16) == 16
assert find(b, 64, 0, 64, 1) == -1
assert find(b, 64, 0, 0, 1) == -1 and find(b, 64, 0, 1, 0) == -1
assert find(bitmap(set(), 8), 8, 0, 8, 1) == 0
assert find(bitmap(set(), 8), 8, 1, 8, 1) == -1
assert find(bitmap({7}, 8), 8, 0, 1, 1) == 0
assert find(bitmap(set(range(8)), 8), 8, 0, 1, 1) == -1
assert lib.pagerun_find(None, 8, 0, 1, 1) == -1

# Randomized comparison with a straightforward reference search.
rng = random.Random(7)
for _ in range(3000):
    nbits = rng.randint(1, 300)
    used = {i for i in range(nbits) if rng.random() < rng.choice((0.05, 0.2, 0.5))}
    data = bitmap(used, nbits)
    first = rng.randint(0, nbits)
    count = rng.randint(1, 40)
    align = rng.choice((1, 1, 2, 4, 8, 16))
    got = find(data, nbits, first, count, align)
    assert got == reference(used, nbits, first, count, align), (nbits, sorted(used), first, count, align, got)
    assert data[0] == data[-1] == 0xA5

print('PASS: contiguous page search (hand cases + 3000 randomized comparisons, guards intact)')
