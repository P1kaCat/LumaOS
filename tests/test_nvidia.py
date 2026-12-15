"""CPU-only NVIDIA snapshot validation; never accesses a GPU or PCI ports.

Compiles the production C module against a synthetic PCI table and serial sink.
The fixture intentionally supplies no PCI write, BAR sizing, MMIO or DMA API.
"""
import ctypes as C
import os
from pathlib import Path
import random
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/tests'
OUT.mkdir(parents=True, exist_ok=True)
fixture = OUT / 'nvidia_fixture.c'
fixture.write_text(r'''
#include "nvidia.h"
static struct pci_device devices[PCI_MAX_DEVICES];
static int count, null_index = -1;
static char log_text[16384];
static unsigned int log_used;
int pci_device_count(void) { return count; }
const struct pci_device *pci_device_at(int index) {
    if (index == null_index || index < 0 || index >= count || index >= PCI_MAX_DEVICES) return 0;
    return &devices[index];
}
void serial_puts(const char *text) {
    while (*text && log_used + 1 < sizeof(log_text)) log_text[log_used++] = *text++;
    log_text[log_used] = 0;
}
void fixture_reset(void) { count = 0; null_index = -1; log_used = 0; log_text[0] = 0; }
void fixture_count(int value) { count = value; }
void fixture_null(int value) { null_index = value; }
void fixture_device(int index, const struct pci_device *device) {
    if (index < 0 || index >= PCI_MAX_DEVICES || !device) return;
    const unsigned char *src = (const unsigned char *)device;
    unsigned char *dst = (unsigned char *)&devices[index];
    for (unsigned int i = 0; i < sizeof(*device); ++i) dst[i] = src[i];
}
const char *fixture_log(void) { return log_text; }
unsigned int fixture_pci_size(void) { return sizeof(struct pci_device); }
unsigned int fixture_info_size(void) { return sizeof(struct nvidia_device_info); }
''', encoding='utf-8')
exports = ['nvidia_decode_bar', 'nvidia_probe_device', 'nvidia_init',
           'nvidia_inventory_count', 'nvidia_inventory_at', 'fixture_reset',
           'fixture_count', 'fixture_null', 'fixture_device', 'fixture_log',
           'fixture_pci_size', 'fixture_info_size']
library = OUT / ('nvidia.dll' if os.name == 'nt' else 'nvidia.so')
command = ['clang', '-O2', '-ffreestanding', '-shared', '-nostdlib',
           '-Wall', '-Wextra', '-Werror', '-I' + str(ROOT/'kernel'),
           str(ROOT/'kernel/nvidia.c'), str(fixture), '-o', str(library)]
command += (['-fuse-ld=lld', '-Wl,/noentry'] + ['-Wl,/export:' + n for n in exports]
            if os.name == 'nt' else ['-fPIC'])
subprocess.run(command, check=True)
lib = C.CDLL(str(library))

class Pci(C.Structure):
    _fields_ = [('bus', C.c_uint8), ('device', C.c_uint8), ('func', C.c_uint8),
                ('vendor', C.c_uint16), ('device_id', C.c_uint16),
                ('base_class', C.c_uint8), ('subclass', C.c_uint8),
                ('prog_if', C.c_uint8), ('header_type', C.c_uint8),
                ('bars', C.c_uint32 * 6), ('num_bars', C.c_uint8),
                ('irq_line', C.c_uint8), ('irq_pin', C.c_uint8),
                ('bar_base', C.c_uint64 * 6), ('bar_size', C.c_uint64 * 6),
                ('bar_flags', C.c_uint8 * 6), ('cap_msi', C.c_uint8),
                ('cap_msix', C.c_uint8), ('cap_pcie', C.c_uint8),
                ('ext_caps', C.c_uint16)]

class Bar(C.Structure):
    _fields_ = [('base', C.c_uint64), ('size', C.c_uint64),
                ('raw_low', C.c_uint32), ('raw_high', C.c_uint32),
                ('slot', C.c_uint8), ('slots', C.c_uint8),
                ('kind', C.c_uint8), ('prefetchable', C.c_uint8),
                ('assigned', C.c_uint8), ('size_known', C.c_uint8),
                ('reserved', C.c_uint16)]

class Info(C.Structure):
    _fields_ = [('vendor', C.c_uint16), ('device_id', C.c_uint16)] + [
        (n, C.c_uint8) for n in ('bus', 'device', 'func', 'subclass', 'prog_if',
                                'irq_line', 'irq_pin', 'bar_count',
                                'assigned_bar_count', 'known_device')
    ] + [('reserved', C.c_uint16), ('bars', Bar * 6)]

assert C.sizeof(Bar) == 32
assert C.sizeof(Pci) == lib.fixture_pci_size()
assert C.sizeof(Info) == lib.fixture_info_size()
lib.nvidia_decode_bar.argtypes = [C.POINTER(Pci), C.c_uint, C.POINTER(Bar)]
lib.nvidia_probe_device.argtypes = [C.POINTER(Pci), C.POINTER(Info)]
lib.nvidia_inventory_at.argtypes = [C.c_int]
lib.nvidia_inventory_at.restype = C.POINTER(Info)
lib.fixture_device.argtypes = [C.c_int, C.POINTER(Pci)]
lib.fixture_log.restype = C.c_char_p

def gpu():
    return Pci(bus=0, device=5, func=0, vendor=0x10de, device_id=0x2504,
               base_class=3, num_bars=6, irq_line=11, irq_pin=1)

def decode(device, slot, expected=0):
    before = bytes(device)
    bar = Bar()
    C.memset(C.byref(bar), 0xa5, C.sizeof(bar))
    assert lib.nvidia_decode_bar(C.byref(device), slot, C.byref(bar)) == expected
    assert bytes(device) == before
    assert bar.size == 0 and bar.size_known == 0
    if expected != 0: assert bytes(bar) == bytes(Bar())
    return bar

device = gpu()
assert decode(device, 0).assigned == 0
device.bars[:] = (0xf1000008, 0xc001, 0x2340000c, 1, 0, 0)
bar = decode(device, 0)
assert (bar.kind, bar.base, bar.prefetchable, bar.slots) == (2, 0xf1000000, 1, 1)
bar = decode(device, 1)
assert (bar.kind, bar.base, bar.prefetchable, bar.slots) == (1, 0xc000, 0, 1)
bar = decode(device, 2)
assert (bar.kind, bar.base, bar.prefetchable, bar.slots) == (3, 0x123400000, 1, 2)
decode(device, 3, -3)
assert decode(device, 4).slots == 1

# Upper-dword low bits must never be interpreted as a new BAR's flags.
device.bars[:] = (0x10000004, 4, 0xf0000000, 0, 0, 0)
assert decode(device, 2).base == 0xf0000000
device.bars[0] = 4
device.bars[1] = 0
bar = decode(device, 0)
assert bar.kind == 3 and bar.base == 0 and not bar.assigned
device.bars[1] = 0xffffffff
assert decode(device, 0).base == 0xffffffff00000000

# No size probing or base+extent arithmetic: no fabricated range/overflow.
rng = random.Random(0x2504)
for _ in range(2000):
    expected = rng.getrandbits(64) & ~15
    flags = 4 | (8 if rng.randrange(2) else 0)
    device = gpu()
    device.bars[0] = (expected & 0xffffffff) | flags
    device.bars[1] = expected >> 32
    bar = decode(device, 0)
    assert bar.base == expected and bar.kind == 3 and bar.slots == 2

for value, expected in [(0xffffffff, -1), (2, -2), (6, -2), (3, -2)]:
    device = gpu();device.bars[0] = value
    decode(device, 0, expected)
    decode(device, 1, expected)
device = gpu();device.bars[5] = 4
decode(device, 5, -1)
for field, value in [('num_bars', 0), ('num_bars', 7), ('header_type', 1),
                      ('device', 32), ('func', 8)]:
    device = gpu();setattr(device, field, value)
    decode(device, 0, -1)
device = gpu();decode(device, 6, -1)
assert lib.nvidia_decode_bar(None, 0, C.byref(Bar())) == -1
assert lib.nvidia_decode_bar(C.byref(device), 0, None) == -1

device = gpu();device.header_type = 0x80
device.bars[:] = (0xf0000000, 0x2000000c, 1, 0xc001, 0, 0)
info = Info();before = bytes(device)
assert lib.nvidia_probe_device(C.byref(device), C.byref(info)) == 0
assert bytes(device) == before
assert (info.vendor, info.device_id, info.known_device) == (0x10de, 0x2504, 1)
assert (info.bar_count, info.assigned_bar_count) == (5, 3)
assert [info.bars[i].slot for i in range(info.bar_count)] == [0, 1, 3, 4, 5]
for field, value, expected in [('vendor', 0x1234, 1), ('base_class', 4, 1),
                              ('device_id', 0xffff, -1), ('num_bars', 7, -1)]:
    invalid = gpu();setattr(invalid, field, value)
    C.memset(C.byref(info), 0xa5, C.sizeof(info))
    assert lib.nvidia_probe_device(C.byref(invalid), C.byref(info)) == expected
    assert bytes(info) == bytes(Info())
device = gpu();device.device_id = 0x7abc
assert lib.nvidia_probe_device(C.byref(device), C.byref(info)) == 0
assert not info.known_device
device = gpu();device.bars[5] = 4
assert lib.nvidia_probe_device(C.byref(device), C.byref(info)) == -1
assert bytes(info) == bytes(Info())
assert lib.nvidia_probe_device(None, C.byref(info)) == -1
assert lib.nvidia_probe_device(C.byref(device), None) == -1

lib.fixture_reset();lib.nvidia_init()
assert lib.nvidia_inventory_count() == 0
assert b'no NVIDIA display controller' in lib.fixture_log()
assert not lib.nvidia_inventory_at(-1) and not lib.nvidia_inventory_at(0)
for count in (-1, 65):
    lib.fixture_reset();lib.fixture_count(count);lib.nvidia_init()
    assert lib.nvidia_inventory_count() == 0
    assert b'invalid PCI inventory' in lib.fixture_log()
lib.fixture_reset()
for i in range(64):
    device = gpu();device.device_id = 0x2504 + i
    lib.fixture_device(i, C.byref(device))
lib.fixture_count(64);lib.nvidia_init()
assert lib.nvidia_inventory_count() == 64
assert lib.nvidia_inventory_at(63).contents.device_id == 0x2543
assert not lib.nvidia_inventory_at(64)
assert b'GPU not initialized' in lib.fixture_log()
lib.fixture_reset();lib.fixture_count(1);lib.fixture_null(0);lib.nvidia_init()
assert lib.nvidia_inventory_count() == 0
assert not lib.nvidia_inventory_at(0)
assert b'presence unknown' in lib.fixture_log()
assert b'no NVIDIA display controller' not in lib.fixture_log()
lib.fixture_reset();device = gpu();device.bars[5] = 4
lib.fixture_device(0, C.byref(device));lib.fixture_count(1);lib.nvidia_init()
assert lib.nvidia_inventory_count() == 0
assert b'controller identified but resource snapshot rejected' in lib.fixture_log()
assert b'no NVIDIA display controller' not in lib.fixture_log()
print('PASS: NVIDIA read-only snapshots, BAR32/64/IO, malformed inputs, 2000 addresses, bounded inventory; CPU simulation only')
