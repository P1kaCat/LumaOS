# SPDX-License-Identifier: GPL-3.0-only
"""Boot LumaOS with a virtio-gpu device next to the standard VGA and check the
Phase 10 virtual GPU driver: the [VGPU10] marker, then a QEMU screen dump of the
virtio-gpu head showing the four test bars (red, green, blue, white).

Run from the repository root after `make build`: python3 tests/test_qemu_virtio_gpu.py
Only QEMU, the OVMF pair in tools/ovmf and Python's standard library are required.
"""
from pathlib import Path
import os
import re
import shutil
import socket
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
os.chdir(ROOT)
serial = Path('build/vgpu-serial.log')
shot = Path('build/vgpu-screen.ppm')
for path in (serial, shot):
    path.unlink(missing_ok=True)
shutil.copyfile('tools/ovmf/OVMF_VARS.fd', 'build/vgpu_ovmf_vars.fd')
shutil.copyfile('build/disk.img', 'build/vgpu-disk.img')

with socket.socket() as probe:
    probe.bind(('127.0.0.1', 0))
    port = probe.getsockname()[1]

args = ['qemu-system-x86_64', '-m', '512M', '-display', 'none', '-no-reboot',
        '-vga', 'none', '-device', 'VGA,id=video0',
        '-device', 'virtio-gpu-pci,id=vgpu',
        '-monitor', f'tcp:127.0.0.1:{port},server=on,wait=off',
        '-drive', 'if=pflash,format=raw,unit=0,file=tools/ovmf/OVMF_CODE.fd,readonly=on',
        '-drive', 'if=pflash,format=raw,unit=1,file=build/vgpu_ovmf_vars.fd',
        '-drive', 'file=fat:rw:build/efi_root,format=raw,media=disk',
        '-drive', 'file=build/vgpu-disk.img,format=raw,if=ide,index=1',
        '-serial', f'file:{serial}']
log_file = open('build/vgpu-qemu.log', 'w')
process = subprocess.Popen(args, stdout=log_file, stderr=subprocess.STDOUT)
log = ''
try:
    deadline = time.time() + 120
    while time.time() < deadline:
        time.sleep(1)
        log = serial.read_text(encoding='utf-8', errors='replace') if serial.exists() else ''
        if '[VGPU10]' in log or 'VGPU10 FAILED' in log or process.poll() is not None:
            break
    if '[VGPU10] virtio-gpu scanout 0' in log:
        with socket.create_connection(('127.0.0.1', port), timeout=10) as mon:
            time.sleep(0.5)
            mon.sendall(f'screendump {shot.as_posix()} vgpu 0\n'.encode())
            for _ in range(20):
                time.sleep(0.5)
                if shot.exists() and shot.stat().st_size > 1000:
                    break
finally:
    if process.poll() is None:
        process.terminate()
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
    log_file.close()

for line in log.splitlines():
    if 'VGPU' in line or 'FAILED' in line:
        print(line)
assert 'VGPU10 FAILED' not in log, 'virtio-gpu driver failed'
m = re.search(r'\[VGPU10\] virtio-gpu scanout 0 shows the test pattern: (\d+)x(\d+) B8G8R8X8, '
              r'scanouts=(\d+), 6 commands, msix-irqs=(\d+)', log)
assert m, 'VGPU10 marker missing'
width, height, scanouts, irqs = map(int, m.groups())
assert scanouts >= 1 and irqs >= 1, (scanouts, irqs)

raw = shot.read_bytes()
header = re.match(rb'P6\s+(\d+)\s+(\d+)\s+255\s', raw)
assert header, 'QEMU did not produce a P6 screen dump of the virtio-gpu head'
sw, sh = int(header[1]), int(header[2])
data = raw[header.end():]
assert (sw, sh) == (width, height), ((sw, sh), (width, height))


def pixel(x, y):
    i = (y * sw + x) * 3
    return tuple(data[i:i + 3])


expected = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)]
for bar, rgb in enumerate(expected):
    for y in (0, sh // 2, sh - 1):
        x = (2 * bar + 1) * sw // 8  # middle of each bar
        assert pixel(x, y) == rgb, (bar, x, y, pixel(x, y))
print(f'PASS: virtio-gpu {width}x{height} scanout shows the four test bars; '
      f'{scanouts} scanout(s), {irqs} MSI-X interrupt(s) on the control queue')
