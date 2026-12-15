# NVIDIA native groundwork

This is a partial, original freestanding C implementation. It does not boot a
NVIDIA GPU, upload firmware, submit commands or provide accelerated graphics.
The existing GOP framebuffer remains the display backend.

## Components and ownership

`kernel/nvidia.c` consumes the existing PCI enumeration through
`pci_device_count()` and the new bounded `pci_device_at()` accessor. It decodes
normal-header NVIDIA display snapshots into a maximum of 64 value records.
BAR addresses are not mapping extents: size remains unknown, and no sizing or
configuration writes occur. Current PCI enumeration covers bus 0 only. An
empty inventory therefore does not establish absence throughout a real PCI
hierarchy. Rejected snapshots and absence are reported separately.

`kernel/nvidia_firmware.c` inspects caller-owned ELF64 little-endian bytes. It
returns borrowed spans for `.fwversion`, opaque `.fwimage` and an optional raw
`.note.gnu.build-id`. It is not an ELF loader or a signature verifier. A caller
may look up a named signature section; presence is not authentication. There is
no filesystem loader or firmware boot call in the kernel integration.

Inputs and output storage must be disjoint and valid for the declared sizes.
Borrowed spans expire when the input storage expires. On rejection, outputs are
cleared. Optional version comparison uses caller-supplied bytes, not a Windows
driver marketing version. Ordinary section indexing is supported; extended
indexing and compressed selected sections are explicitly unsupported. Section,
name-table and version budgets are declared in the header. Selected payloads
cannot overlap one another, ELF control metadata or other file-backed sections.

## Provenance

The PCI and ELF code is original. No Windows driver pseudocode or proprietary
firmware bytes are included in this repository. Public format references:

- [ELF header](https://gabi.xinuos.com/v42/elf/02-eheader.html)
- [ELF sections](https://gabi.xinuos.com/v42/elf/03-sheader.html)
- [NVIDIA public GSP container preparation](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/61dcc93722ecb418bb5f2e00923f05b4b8051dd1/src/nvidia/src/kernel/gpu/gsp/kernel_gsp.c#L6396-L6608)

The pinned NVIDIA source is a design reference, not the exact source for the
Windows binary under analysis. Installed firmware metadata can be checked
locally with `--firmware PATH`; firmware is read without copying or executing it.

## Validation

With clang and Python available:

```
python tests/test_nvidia.py
python tests/test_nvidia_firmware.py
make image userprogs PYTHON=python
python tests/test_qemu_console.py
python tests/test_qemu_console.py --profile run --repeat-exec
```

Both production modules compile with the kernel's freestanding flags and
`-Werror`. Host tests exercise the production C, including malformed snapshots,
2,000 BAR addresses, truncations, duplicate sections, overlapping payloads,
version comparison and 2,000 mutations. Windows additionally puts every prefix
of the synthetic ELF at an inaccessible page boundary (577 cases). CI executes
the portable host tests without requiring proprietary firmware files.

The QEMU regression asserts the NVIDIA absence log for the two existing VGA
profiles while retaining their graphics, input, Ring 3 and lifecycle checks.
This validates boot integration in those profiles, not a NVIDIA device model.
The parser is tested on the host; merely linking it into the kernel does not
constitute an in-kernel firmware execution test.

## Required contracts before hardware work

The repository does not yet supply a GPU-ready contract for BAR resource
ownership and extent, device cache mappings, DMA-visible addresses/coherence,
IOMMU, interrupt lifetime, reset recovery or authenticated firmware bootstrap.
`kmalloc`, physical pages and `map_page` are not assumed to satisfy those
contracts. No replacement ABI has been invented here. These gaps and the
absence of an Ampere GPU model prevent claims of hardware validation.

Next work should trace explicit chip/family dispatch and firmware/RPC revision
from saved evidence, then specify the missing kernel services against actual
LumaOS implementation. Any simulated transport must retain a separate status
from real GSP startup. No hardware, stress or performance pass is recorded.
