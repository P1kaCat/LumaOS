# SPDX-License-Identifier: GPL-3.0-only
"""Boot LumaOS on QEMU q35 (PCIe, ACPI MCFG) and check Phase 7f.2 enumeration
(and the Phase 7f.3 MSI-X interrupt from the NVMe behind a root port):
ECAM configuration access, devices behind a PCIe root port, capabilities and
extended capabilities, and BAR sizing.

Run from the repository root after `make build`: python3 tests/test_qemu_q35.py
Only QEMU, the OVMF pair in tools/ovmf and Python's standard library are required.
"""
from pathlib import Path
import os
import re
import shutil
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
os.chdir(ROOT)
serial = Path('build/q35-serial.log')
serial.unlink(missing_ok=True)
shutil.copyfile('tools/ovmf/OVMF_VARS.fd', 'build/q35_ovmf_vars.fd')
# Blank NVMe image: the bootloader takes the first FAT volume it finds, so the
# only filesystem must be the EFI root that holds kernel.elf.
Path('build/q35-nvme.img').write_bytes(bytes(1 << 20))

args = ['qemu-system-x86_64', '-machine', 'q35', '-m', '512M',
        '-display', 'none', '-no-reboot', '-monitor', 'none',
        '-drive', 'if=pflash,format=raw,unit=0,file=tools/ovmf/OVMF_CODE.fd,readonly=on',
        '-drive', 'if=pflash,format=raw,unit=1,file=build/q35_ovmf_vars.fd',
        '-drive', 'file=fat:rw:build/efi_root,format=raw,media=disk',
        '-device', 'pcie-root-port,id=rp1,bus=pcie.0,chassis=1,slot=1',
        '-device', 'pcie-root-port,id=rp2,bus=pcie.0,chassis=2,slot=2',
        '-drive', 'file=build/q35-nvme.img,if=none,id=nvm0,format=raw',
        '-device', 'nvme,serial=q35nvme,drive=nvm0,bus=rp1',
        '-device', 'qemu-xhci,id=xhci,bus=rp2',
        '-serial', f'file:{serial}']
log_file = open('build/q35-qemu.log', 'w')
process = subprocess.Popen(args, stdout=log_file, stderr=subprocess.STDOUT)
log = ''
try:
    deadline = time.time() + 90
    while time.time() < deadline:
        time.sleep(1)
        log = serial.read_text(encoding='utf-8', errors='replace') if serial.exists() else ''
        if '[MSI7f3] MSI-X delivery' in log or 'FAILED' in log or process.poll() is not None:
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

relevant = [line for line in log.splitlines()
            if any(k in line for k in ('FAILED', '[MSI', '[NVME', 'NVMe', '[PCI7', 'BAR0', '1B36'))]
print('\n'.join(relevant[-40:]))
assert 'PCI7f2 self-test FAILED' not in log, 'PCI7f2 self-test failed'
assert '[PCI] configuration access: ECAM (MCFG)' in log, 'ECAM not used on q35'
summary = re.search(r'\[PCI7f2\] caps \+ BAR sizing OK: buses=(\d+) bridges=(\d+) behind-bridge=(\d+) '
                    r'bar64=(\d+) msi=(\d+) msix=(\d+) pcie=(\d+) ext-caps=(\d+) ecam=on', log)
assert summary, 'PCI7f2 marker missing'
buses, bridges, behind, bar64, msi, msix, pcie, ext = map(int, summary.groups())
assert buses >= 3 and bridges >= 2 and behind >= 2, (buses, bridges, behind)
assert bar64 >= 2 and msix >= 2 and pcie >= 4 and ext >= 1, (bar64, msix, pcie, ext)
assert re.search(r'\[PCI\] 0[1-9A-F]:00\.0 vendor=1B36 device=0010 ', log), 'NVMe behind a root port not found'
assert re.search(r'\[PCI\] 0[1-9A-F]:00\.0 vendor=1B36 device=000D ', log), 'xHCI behind a root port not found'
assert 'MSI7f3 self-test FAILED' not in log
assert '[MSI7f3] MSI-X delivery test passed' in log, 'MSI-X delivery behind a PCIe root port missing'
print('PASS: q35 MSI-X delivery from the NVMe behind a PCIe root port')
print(f'PASS: q35 ECAM enumeration; buses={buses} bridges={bridges} behind-bridge={behind} '
      f'bar64={bar64} msi={msi} msix={msix} pcie={pcie} ext-caps={ext}')
