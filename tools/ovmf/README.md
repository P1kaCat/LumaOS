# OVMF firmware for QEMU

Supply a matching x86-64 OVMF code image and NVRAM template from the same
distribution package. Store them in this directory as `OVMF_CODE.fd` and
`OVMF_VARS.fd`.

On Ubuntu 22.04, install the `ovmf` package and copy its 4 MiB pair:

```sh
sudo apt-get install ovmf
cp /usr/share/OVMF/OVMF_CODE_4M.fd tools/ovmf/OVMF_CODE.fd
cp /usr/share/OVMF/OVMF_VARS_4M.fd tools/ovmf/OVMF_VARS.fd
```

GitHub Actions uses this pair. On Windows, a QEMU distribution that ships
EDK II firmware can provide the pair. For the standard QEMU firmware
layout, copy `share/edk2-x86_64-code.fd` and `share/edk2-i386-vars.fd`
to the names above. Use the non-Secure Boot code image.

LumaOS opens the code image read-only and writes NVRAM to a working copy
under `build/`. Firmware is supplied separately and remains subject to
the distributor's terms. Keep the notices supplied with your firmware.
