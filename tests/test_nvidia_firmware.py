"""CPU-only validation of production firmware inspection, never firmware boot.

Synthetic ELF vectors exercise bounds and ambiguity, then an optional local
firmware is cross-checked with Python's independent struct decoder. Proprietary
firmware is neither copied into the repository nor executed.
"""
import argparse
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import random
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/tests'
OUT.mkdir(parents=True, exist_ok=True)
args = argparse.ArgumentParser()
args.add_argument('--firmware', type=Path, action='append', default=[])
options = args.parse_args()
library = OUT / ('nvidia_firmware.dll' if os.name == 'nt' else 'nvidia_firmware.so')
cmd = ['clang', '-O2', '-ffreestanding', '-shared', '-nostdlib', '-fno-stack-protector',
       '-Wall', '-Wextra', '-Werror', str(ROOT/'kernel/nvidia_firmware.c'), '-o', str(library)]
cmd += (['-fuse-ld=lld', '-Wl,/noentry', '-Wl,/export:nvfw_inspect',
         '-Wl,/export:nvfw_find_section'] if os.name == 'nt' else ['-fPIC'])
subprocess.run(cmd, check=True)
lib = C.CDLL(str(library))
class Span(C.Structure):
    _fields_ = [('data', C.c_void_p), ('size', C.c_size_t), ('file_offset', C.c_uint64)]
class Metadata(C.Structure):
    _fields_ = [('version', Span), ('image', Span), ('build_id_note', Span),
                ('machine', C.c_uint16), ('section_count', C.c_uint16),
                ('version_checked', C.c_uint8), ('authentication_performed', C.c_uint8),
                ('reserved', C.c_uint16)]
lib.nvfw_inspect.argtypes = [C.c_void_p, C.c_size_t, C.c_void_p, C.c_size_t,
                            C.POINTER(Metadata)]
lib.nvfw_inspect.restype = C.c_int
lib.nvfw_find_section.argtypes = [C.c_void_p, C.c_size_t, C.c_void_p, C.c_size_t,
                                C.POINTER(Span)]
lib.nvfw_find_section.restype = C.c_int
assert C.sizeof(Metadata) == 80

def fixture():
    data = bytearray(576)
    ident = b'\x7fELF\x02\x01\x01' + b'\0' * 9
    struct.pack_into('<16sHHIQQQIHHHHHH', data, 0, ident, 1, 243, 1,
                     0, 0, 256, 0, 64, 0, 0, 64, 5, 1)
    names = b'\0.shstrtab\0.fwversion\0.fwimage\0.note.gnu.build-id\0'
    data[64:64+len(names)] = names
    data[128:138] = b'615.78.05\0'
    data[160:192] = bytes(range(32))
    data[208:244] = b'\0' * 36
    for i, (name, typ, off, size) in enumerate([
        ('', 0, 0, 0), ('.shstrtab', 3, 64, len(names)),
        ('.fwversion', 1, 128, 10), ('.fwimage', 1, 160, 32),
        ('.note.gnu.build-id', 7, 208, 36)]):
        name_index = 0 if not name else names.index(name.encode())
        struct.pack_into('<IIQQQQIIQQ', data, 256+i*64, name_index, typ,
                         0, 0, off, size, 0, 0, 1, 0)
    return data

def inspect(data, expected=None, size=None):
    # The backing buffer stays alive until callers finish reading borrowed views.
    buf = C.create_string_buffer(bytes(data))
    meta = Metadata()
    C.memset(C.byref(meta), 0xa5, C.sizeof(meta))
    result = lib.nvfw_inspect(buf, len(data) if size is None else size,
                              expected, len(expected) if expected is not None else 0,
                              C.byref(meta))
    if result != 0:
        assert bytes(meta) == b'\0' * C.sizeof(meta), (result, bytes(meta).hex())
    else:
        assert meta.authentication_performed == 0 and meta.reserved == 0
        for view in [meta.version, meta.image, meta.build_id_note]:
            if view.size:
                assert view.file_offset <= len(data)
                assert view.size <= len(data)-view.file_offset
                assert view.data == C.addressof(buf)+view.file_offset
    return result, meta, buf

data = fixture()
r, meta, keep = inspect(data)
assert r == 0 and meta.machine == 243 and meta.section_count == 5
assert C.string_at(meta.version.data, meta.version.size) == b'615.78.05'
assert (meta.image.file_offset, meta.image.size) == (160, 32)
assert meta.version_checked == 0
assert inspect(data, b'615.78.05')[1].version_checked == 1
assert inspect(data, b'617.42')[0] == -4
assert inspect(data, b'')[0] == -1
assert inspect(data, b'x'*129)[0] == -6
for cut in range(len(data)):
    assert inspect(data, size=cut)[0] != 0
assert lib.nvfw_inspect(None, 0, None, 0, None) == -1

def changed(offset, fmt, value):
    bad = fixture()
    struct.pack_into(fmt, bad, offset, value)
    return bad

cases = [
    (changed(0, '<I', 0), -1), (changed(4, '<B', 1), -2),
    (changed(5, '<B', 2), -2), (changed(6, '<B', 2), -1),
    (changed(20, '<I', 2), -1), (changed(52, '<H', 63), -1),
    (changed(40, '<Q', (1 << 64)-32), -1),
    (changed(58, '<H', 63), -2), (changed(60, '<H', 0), -2),
    (changed(60, '<H', 4097), -6), (changed(62, '<H', 0xffff), -2),
    (changed(62, '<H', 5), -1), (changed(256+4, '<I', 1), -1),
    (changed(256+64+4, '<I', 8), -2),
    (changed(256+128, '<I', 65535), -1),
    (changed(256+128+8, '<Q', 0x800), -2),
    (changed(256+192+4, '<I', 8), -1),
    (changed(256+192+24, '<Q', (1 << 64)-16), -1),
    (changed(256+192+32, '<Q', (1 << 64)-16), -1),
    (changed(256+192+32, '<Q', 0), -1),
    (changed(256+192, '<I', 0), -3),
    (changed(137, '<B', 1), -1), (changed(130, '<B', 0), -1),
    # Last NUL of version overlaps image: must not lose that byte in validation.
    (changed(256+192+24, '<Q', 137), -1),
    (changed(256+192+24, '<Q', 0), -1),
    (changed(256+192+24, '<Q', 64), -1),
    (changed(256+192+24, '<Q', 300), -1),
]
for bad, expected in cases:
    assert inspect(bad)[0] == expected, (expected, inspect(bad)[0])
# Duplicate .fwversion must not silently select a first or last definition.
bad = fixture()
bad[256+256:256+320] = bad[256+128:256+192]
assert inspect(bad)[0] == -5
no_note = changed(60, '<H', 4)
assert inspect(no_note)[0] == 0 and inspect(no_note)[1].build_id_note.size == 0
# Non-selected, file-backed section aliasing the image is still ambiguous.
bad = fixture()
struct.pack_into('<I', bad, 256+256, 0)       # Name becomes empty, no build-id match.
struct.pack_into('<Q', bad, 256+256+24, 160) # Alias another payload's bytes.
assert inspect(bad)[0] == -1
span = Span()
buf = C.create_string_buffer(bytes(data))
assert lib.nvfw_find_section(buf, len(data), b'.fwimage', 8, C.byref(span)) == 0
assert (span.file_offset, span.size) == (160, 32)
assert lib.nvfw_find_section(buf, len(data), b'.absent', 7, C.byref(span)) == -3
assert bytes(span) == b'\0' * C.sizeof(span)

# Deterministic malformed-header mutations: bounded outcomes, unchanged input,
# and zero output on every rejection. This is not a hardware-model test.
rng = random.Random(0x475350)
for _ in range(2000):
    bad = fixture()
    for _ in range(rng.randrange(1, 5)):
        off = rng.randrange(len(bad))
        bad[off] ^= rng.randrange(1, 256)
    before = bytes(bad)
    assert inspect(bad)[0] in (0, -1, -2, -3, -4, -5, -6)
    assert bytes(bad) == before

# Place every truncated prefix directly before an inaccessible page. This
# catches reads past the caller's declared file boundary in production C.
guard_cases = 0
if os.name == 'nt':
    kernel32 = C.WinDLL('kernel32', use_last_error=True)
    class SystemInfo(C.Structure):
        _fields_ = [('arch', C.c_uint16), ('reserved', C.c_uint16),
                    ('page_size', C.c_uint32), ('minimum', C.c_void_p),
                    ('maximum', C.c_void_p), ('mask', C.c_size_t),
                    ('processors', C.c_uint32), ('processor_type', C.c_uint32),
                    ('granularity', C.c_uint32), ('level', C.c_uint16),
                    ('revision', C.c_uint16)]
    info = SystemInfo()
    kernel32.GetSystemInfo.argtypes = [C.POINTER(SystemInfo)]
    kernel32.GetSystemInfo(C.byref(info))
    page = info.page_size
    assert page >= len(data)
    kernel32.VirtualAlloc.argtypes = [C.c_void_p, C.c_size_t, C.c_uint32, C.c_uint32]
    kernel32.VirtualAlloc.restype = C.c_void_p
    kernel32.VirtualProtect.argtypes = [C.c_void_p, C.c_size_t, C.c_uint32, C.POINTER(C.c_uint32)]
    kernel32.VirtualFree.argtypes = [C.c_void_p, C.c_size_t, C.c_uint32]
    allocation = kernel32.VirtualAlloc(None, page * 2, 0x3000, 0x04)
    assert allocation, C.get_last_error()
    try:
        old = C.c_uint32()
        assert kernel32.VirtualProtect(allocation + page, page, 0x01, C.byref(old))
        for size in range(len(data) + 1):
            start = allocation + page - size
            if size:
                C.memmove(start, bytes(data[:size]), size)
            meta = Metadata()
            result = lib.nvfw_inspect(start, size, None, 0, C.byref(meta))
            assert (result == 0) == (size == len(data)), (size, result)
            if result:
                assert bytes(meta) == b'\0' * C.sizeof(meta)
            guard_cases += 1
    finally:
        assert kernel32.VirtualFree(allocation, 0, 0x8000)

real_results = []
for path in options.firmware:
    raw = path.read_bytes()
    r, meta, keep = inspect(raw)
    assert r == 0, (str(path), r)
    # Cross-check file ranges with an independent standard ELF struct decoder.
    shoff = struct.unpack_from('<Q', raw, 40)[0]
    count, stridx = struct.unpack_from('<HH', raw, 60)
    strings_header = struct.unpack_from('<IIQQQQIIQQ', raw, shoff+stridx*64)
    strings = raw[strings_header[4]:strings_header[4]+strings_header[5]]
    sections = {}
    for index in range(count):
        h = struct.unpack_from('<IIQQQQIIQQ', raw, shoff+index*64)
        name = strings[h[0]:].split(b'\0', 1)[0].decode('ascii')
        sections[name] = (h[4], h[5])
    version = C.string_at(meta.version.data, meta.version.size)
    assert (meta.version.file_offset, meta.version.size+1) == sections['.fwversion']
    assert (meta.image.file_offset, meta.image.size) == sections['.fwimage']
    assert inspect(raw, version)[0] == 0
    assert inspect(raw, b'not-the-firmware-version')[0] == -4
    signature_names = [n for n in sections if n.startswith('.fwsignature_')]
    for name in signature_names:
        view = Span()
        assert lib.nvfw_find_section(keep, len(raw), name.encode(), len(name), C.byref(view)) == 0
        assert (view.file_offset, view.size) == sections[name]
    real_results.append({'path': str(path), 'sha256': hashlib.sha256(raw).hexdigest(),
                         'bytes': len(raw), 'version': version.decode('ascii'),
                         'machine': meta.machine, 'section_count': meta.section_count,
                         'image_offset': meta.image.file_offset, 'image_bytes': meta.image.size,
                         'signature_sections': signature_names,
                         'authentication_performed': False, 'firmware_executed': False})
(OUT/'nvidia-firmware-offline.json').write_text(json.dumps({
    'synthetic_truncations': len(data), 'malformed_vectors': len(cases),
    'mutations': 2000, 'guard_page_cases': guard_cases, 'real_files': real_results,
    'validation': 'CPU-only offline parsing; not firmware boot or hardware pass'}, indent=2), encoding='utf-8')
print('PASS: firmware ELF bounds, truncation, duplicate names, overlap, version, 2000 mutations; CPU-only')
if guard_cases:
    print('PASS:', guard_cases, 'prefixes at an inaccessible page boundary')
if real_results:
    print('PASS: offline metadata for', len(real_results), 'installed firmware files; no copy or execution')
