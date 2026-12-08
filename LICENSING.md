# Licensing notes

LumaOS project code covered by the migration is available under GPL-3.0-only.
The [LICENSE](LICENSE) file contains the GNU GPL version 3 text. Source
headers specify version 3 only. Copyright (c) 2026 Kyllian / P1kaCat.

## Transition from the LumaOS Community License v1.0

This transition applies to code and versions for which LumaOS has the
rights needed to grant GPL-3.0-only. The former non-commercial limits
on use, sale, forks, and redistribution do not apply to the code covered
by the new grant. GPLv3 governs distribution of that code.

Older releases, tags, and commits retain their original notices. The migration
does not retroactively change the terms under which they were published.

## Third-party components and tools

OVMF is external firmware used to boot QEMU. It retains its upstream terms.
TianoCore publishes [OVMF component notices](https://github.com/tianocore/edk2/blob/master/OvmfPkg/License.txt),
including the BSD-2-Clause-Patent license and other applicable licenses.
The previously tracked images matched the historical download mirror, but
their exact source package and complete notices were not recorded. The
current tree obtains firmware separately. See [OVMF setup](tools/ovmf/README.md).

Clang, LLD, GNU Make, Python, QEMU, and GitHub Actions are external tools
or services used to build or test LumaOS. Their own terms continue to apply.
The [project identity policy](TRADEMARKS.md) is separate from the code license.
