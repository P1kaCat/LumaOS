<p align="center">
  <img src="assets/logo.png" alt="LumaOS logo" width="220">
</p>

# LumaOS

LumaOS is an experimental x86-64 operating system for gaming. The long-term
goal is a console-style interface with controller navigation and a native
gaming runtime. Today it boots in QEMU through UEFI and includes a shell,
a framebuffer console, and a user-space compositor. See the [roadmap](ROADMAP.md)
for the current status.

## Build and run

Install Clang, LLD, GNU Make, Python 3, and QEMU. Follow the
[OVMF setup instructions](tools/ovmf/README.md) to supply the firmware.

```sh
git clone https://github.com/P1kaCat/LumaOS.git
cd LumaOS
make build
make run
```

See the [toolchain guide](TOOLCHAIN.md) for platform-specific setup and the
[contribution guide](CONTRIBUTING.md) for test commands. To try the compositor,
enter `run multi.elf` at the LumaOS shell.

## Documentation

- [Architecture](ARCHITECTURE.md)
- [Roadmap](ROADMAP.md)
- [Requirements](requirements.md)
- [Project vision](docs/vision.md)
- [Development notes](docs/development-notes.md)
- [Contributing](CONTRIBUTING.md)

## License

LumaOS is licensed under the GNU General Public License, version 3 only (GPL-3.0-only),
with an additional permission for combination with
[LumaGPUDriver](https://github.com/P1kaCat/LumaGPUDriver), described in the
[licensing notes](LICENSING.md).

Copyright (c) 2026 Kyllian / P1kaCat.

See [LICENSE](LICENSE), [licensing notes](LICENSING.md), and the
[project identity policy](TRADEMARKS.md).
