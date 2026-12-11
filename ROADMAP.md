# LumaOS Roadmap

LumaOS is a gaming-first operating system built from scratch for x86_64.

---

## CI/CD
**Status: ✅ Operational**

Validated on Ubuntu 22.04 / QEMU 6.2 at `303d27d`:
[Build & Test](https://github.com/P1kaCat/LumaOS/actions/runs/34140244402) and
[xHCI Driver Test](https://github.com/P1kaCat/LumaOS/actions/runs/34140244405) PASS.
**23/23 unchanged markers**, interactive `cat`, `run`, `exit`, free pages
**7591 before == 7591 final**. Keyboard routing, missing xHCI discovery marker
and Linux disk-lock conflict corrected. Physical/USB HID input remains untested.

- [x] GitHub Actions workflow (`.github/workflows/build.yml`)
- [x] Build job: `make clean && make` on `ubuntu-22.04` with `clang + lld`
- [x] Artifact verification: `kernel.elf`, `BOOTX64.EFI`, `disk.img`
- [x] QEMU boot test: headless `-display none`, `-no-reboot`
- [x] Serial output capture via `-serial file:serial.log`
- [x] Shell input injection via QEMU monitor (`sendkey` on unix socket)
- [x] Boot marker verification (23 markers):
  - `LumaOS`, `Kernel is alive!`, `[ATA]`, `[FAT32]`
  - `Phase 4+5 regression test passed`, `[VFS] test passed`, `[SYSCALL6] test passed`
  - `[CAT6] test passed`, `[INIT5] test passed`, `[EXEC12] test passed`
  - `[PCI7] devices:`, `[ACPI7a2] tables parsed`, `[APIC7a3]`, `[PCI7a4]`
  - `[XHCI7b1]`, `[XHCI7b2] reset + rings ready`, `[XHCI7b3] port reset + slot enabled`
  - `[XHCI7b4] device addressed + descriptor parsed`
  - `[AHCI7c] controller initialized + ports scanned`
  - `[NVME7d] controller initialized + admin queue ready`
  - `[E1000-8] ethernet controller initialized + MAC read`
  - `[HDA7e] audio controller initialized + CORB/RIRB ready`
  - `[NET8] network stack (ARP + IPv4 + ICMP + UDP) initialized`
- [x] Serial log artifact upload on failure

Commits: `da6ede8` (initial workflow + outb fix), `e3915b7` (headless `-display none`), `d9c4dbe` (monitor `sendkey` injection), `e699f05` (added [VFS] + [SYSCALL6] markers), `c15678e` (added [INIT5] marker), `8065462` (added [CAT6] marker + cat sendkey)

---

## Phase 0 — Foundations
**Status: ✅ Completed**

- [x] UEFI bootloader
- [x] ELF kernel loading
- [x] Bootloader → kernel handoff
- [x] Framebuffer and memory map
- [x] GDT / IDT / ISR / PIC
- [x] 4-level paging
- [x] Kernel heap allocator
- [x] PIT timer
- [x] Keyboard input
- [x] Preemptive scheduler

---

## Phase 1 — User Mode
**Status: ✅ Completed**

- [x] Ring 3 execution
- [x] TSS / RSP0
- [x] System calls
- [x] First user program
- [x] Ring 3 → Ring 0 transitions
- [x] Scheduler + user mode
- [x] QEMU validation

---

## Phase 2 — Memory Isolation
**Status: ✅ Completed**

- [x] Supervisor-only kernel pages
- [x] User memory region
- [x] User code in Ring 3
- [x] Kernel-access page fault protection
- [x] Expected page fault handling
- [x] Isolated syscalls
- [x] QEMU validation

---

## Phase 3 — Processes
**Status: ✅ Completed**

- [x] Process structure and PID management
- [x] User process creation and termination
- [x] Process-aware scheduler
- [x] `exit` syscall
- [x] Multiple simultaneous user processes
- [x] Per-process address spaces
- [x] Per-process CR3 and kernel stack
- [x] Inter-process isolation
- [x] Inter-process page fault validation

---

## Phase 4 — Advanced Virtual Memory
**Status: ✅ Completed**

### Physical memory
- [x] 4 KB physical page allocator
- [x] `alloc_page()` / `free_page()`
- [x] Page reuse validation

### Virtual memory
- [x] `map_page()` / `unmap_page()`
- [x] 4-level page table traversal
- [x] Dynamic page table allocation
- [x] `invlpg` after mapping changes
- [x] Dynamic mapping read/write tests
- [x] Page fault after unmapping

### Process memory
- [x] Separate CR3 and page tables
- [x] Inter-process memory protection
- [x] User page cleanup on termination
- [x] Memory leak detection
- [x] Kernel/user PID collision fix

### User memory
- [x] User heap and `sbrk`
- [x] Lazy allocation through page faults
- [x] Not-present vs. protection-violation handling
- [x] Dynamic user stack
- [x] Stack growth through page faults

---

## Phase 5 — Syscalls & Userland
**Status: ✅ Completed**

### Syscall API
- [x] Stable syscall table (IDs 0–7)
- [x] `write(0)`, `read(1)`, `exit(2)`, `getpid(3)`
- [x] `sbrk(4)`, `sleep(5)`, `yield(6)`, `getpages(7)`
- [x] Unknown syscall handling (`-1`)
- [x] Error-return validation

### Keyboard
- [x] Keyboard IRQ
- [x] Scancode Set 1
- [x] 256-byte keyboard ring buffer
- [x] Scancode → character conversion
- [x] Native French AZERTY layout (two tables: unshifted + shifted)
- [x] Shift handling and AZERTY special characters
- [x] `$` escape sequence warning fix

### Scheduler & timing
- [x] `SLEEPING` task state
- [x] Global `system_ticks`
- [x] Automatic wake-up
- [x] `sleep(ticks)` / `yield()`
- [x] 50 Hz timer

### Shell
- [x] Ring 3 interactive shell
- [x] Character echo and backspace
- [x] Command input and parsing
- [x] `help`, `pid`, `mem`, `sleep N`, `exit`
- [x] Numeric `itoa`
- [x] AZERTY validation
- [x] RAX/AL echo clobber bug fix

### Regression testing
- [x] Phase 4 regression tests
- [x] Shell termination test
- [x] User page leak fix (free_user_pages frees stack data + PT page)
- [x] `free pages: before == final`
- [x] Full Phase 4 + Phase 5 QEMU validation

### Init → Shell process model
- [x] `init` program (PID 1, runs regression tests then spawns shell)
- [x] Clean `init → shell` separation (init_code.S + shell_code.S)
- [x] Syscall 11 (`spawn`) — init spawns shell as PID 2
- [x] `[INIT5] test passed` CI marker
- [x] User program loader from a file (ELF64 via syscall 12)

---

## Phase 6 — Filesystem & Storage
**Status: ✅ Completed**

### Layered architecture
```
Userland → Syscalls → VFS → FAT32 → Block Device → ATA/IDE → Disk
```

### Block device layer — ✅ Done
- [x] ATA/IDE PIO driver (`ata.c`/`ata.h`, LBA28, polled mode)
- [x] `ata_init()`: IDENTIFY, sector count detection
- [x] `ata_read_sector()`: PIO read 512 bytes
- [x] Sector read test in QEMU (boot signature 0x55AA)
- [x] Disk image generator (`tools/create_disk.py`, 64MB FAT32)

### FAT32 layer — ✅ Done
- [x] Packed on-disk structures (BPB + dir entry)
- [x] `fat32_init()`: BPB parsing, layout computation
- [x] `fat32_read_cluster()`: cluster read via ATA sectors
- [x] `fat32_next_cluster()`: FAT chain walk (one-sector cache)
- [x] `fat32_list_root()`: root directory listing with callback
- [x] 8.3 short name parsing
- [x] QEMU validation (HELLO.TXT, TEST.TXT listed)

### VFS layer — ✅ Done
- [x] File descriptor table (`vfs.c`/`vfs.h`, 8 slots)
- [x] `vfs_open()`: path → fd via fat32_lookup
- [x] `vfs_close()`: fd release with validation
- [x] `vfs_read()`: fd → kernel buffer, position tracking, EOF
- [x] Error codes: `VFS_ERR_NOT_FOUND`, `VFS_ERR_BAD_FD`
- [x] Kernel-space test in QEMU (HELLO.TXT read, EOF, invalid path/FD)

### Syscalls — ✅ Done
- [x] `open(path)` → fd (syscall 8, RDI=path)
- [x] `close(fd)` (syscall 9, RDI=fd)
- [x] `read(fd, buf, len)` → bytes read (syscall 10, RDI=fd, RSI=buf, RDX=len)
- [x] User pointer validation: `validate_user_ptr()` checks address range + page mappings (PRESENT/USER/WRITABLE)
- [x] Bounded string copy: `copy_str_from_user()` (max 64 bytes, page boundary checks)
- [x] Error codes: file not found, bad fd, invalid pointer
- [x] Ring 3 regression test (10 tests, `[SYSCALL6] test passed`)
- [x] Large page fix: `get_page()` handles 2MB/1GB pages (PTE_PS)

### Userland — ✅ Done
- [x] `cat hello.txt` shell command (open → read loop → write → close)
- [x] Error handling: file not found, read error, EOF
- [x] Automated `[CAT6] test passed` CI marker (init_code.S)
- [x] CI sendkey injection: `cat hello.txt` typed in shell via QEMU monitor
- [x] **ELF64 user program loader** (spawn_file / syscall 12)
  - [x] ELF64 header validation (magic, class, endianness, type, machine)
  - [x] Program header parsing (PT_LOAD segments)
  - [x] Per-segment page allocation and mapping at p_vaddr
  - [x] File data copy (p_filesz bytes from file offset)
  - [x] BSS zero-fill (p_memsz - p_filesz)
  - [x] Permission mapping (PF_R → PTE_USER, PF_W → PTE_WRITABLE, PF_X)
  - [x] Entry point: RIP = e_entry from ELF header
  - [x] Standalone ELF64 user program (userprogs/hello.S + userprog.ld)
  - [x] `run FILE` shell command (syscall 12 = exec)
  - [x] Init exec test: loads prog.elf, verifies spawn, sleeps for execution
  - [x] Multi-cluster FAT32 file support (create_disk.py)
  - [x] Automated `[EXEC12] test passed` CI marker
  - [x] CI sendkey injection: `run prog.elf` typed in shell via QEMU monitor

Commits: `828e808` (ATA+FAT32+VFS+cat), `c4fe2c2` (ELF64 loader + syscall 12), `f604616` (loader hardening + AZERTY dot fix)

---

## Phase 7 — Drivers
**Status: 🔄 In Progress**

### PCI Bus Enumeration — ✅ Done (Phase 7a.1)
- [x] PCI config space access (0xCF8/0xCFC, read32/read16/read8)
- [x] Bus 0 enumeration (32 devices × 8 functions, multifunction-aware)
- [x] Vendor/device/class/subclass/prog_if/header_type/BARs/IRQ
- [x] `pci_find_device()` and `pci_find_class()` for driver discovery
- [x] `[PCI7] devices:` CI marker
- Commit: `e592466`

### ACPI Table Parsing — ✅ Done (Phase 7a.2)
- [x] UEFI bootloader: find RSDP in EFI configuration tables (ACPI 2.0+ GUID)
- [x] RSDP passed to kernel via handoff struct (`ho->rsdp`)
- [x] RSDP validation (signature "RSD PTR ", checksum, revision check)
- [x] XSDT parsing (signature validation, checksum, entry enumeration)
- [x] MADT (APIC) parsing: LAPIC address, flags, IOAPIC entries
- [x] FADT (FACP) parsing: SCI_INT, SMI_CMD, PM registers, DSDT pointer
- [x] MCFG parsing (if available — ECAM base, bus range)
- [x] `acpi_find_table()` API for future drivers
- [x] `[ACPI7a2] tables parsed` CI marker

### Local APIC + I/O APIC — ✅ Done (Phase 7a.3)
- [x] Disable legacy 8259 PIC (mask all interrupts)
- [x] Enable LAPIC (SVR, TPR=0, mask LINT0/LINT1/timer/error LVTs)
- [x] I/O APIC initialization (index/data window access)
- [x] ISA IRQ → GSI mapping via ACPI interrupt source overrides
- [x] I/O APIC redirection entries (24 entries, mask/unmask)
- [x] Route ISA IRQs 0-15 to vectors 32-47 (same as PIC remap)
- [x] Unmask timer (IRQ0 → GSI 2 via override) and keyboard (IRQ1 → GSI 1)
- [x] LAPIC EOI replaces PIC EOI in irq_default_handler
- [x] `[APIC7a3] LAPIC + IOAPIC enabled` CI marker

### PCI Interrupt Routing — ✅ Done (Phase 7a.4)
- [x] Read PIIX3 PIRQ routing registers (0x60-0x63)
- [x] Map PCI devices → INT pin → PIRQ → GSI 16-19 → I/O APIC
- [x] Add IDT entries for vectors 48-51 (PCI GSIs 16-19)
- [x] Configure I/O APIC redirection entries (active-low, level-triggered)
- [x] All PCI IRQs masked (no device drivers yet — will be unmasked per-driver)
- [x] Print full routing table (slot, pin, PIRQ, GSI, vector, ISA IRQ)
- [x] `[PCI7a4] IRQ routing OK` CI marker

### xHCI USB Controller Discovery — ✅ Done (Phase 7b.1)
- [x] PCI config space write support (pci_config_write16/32)
- [x] PCI device enablement (Memory Space + Bus Master + I/O Space)
- [x] Add QEMU xHCI device (`-device qemu-xhci`) to CI
- [x] Discover xHCI controller via PCI class 0C/03/30
- [x] Read BAR0 MMIO base address
- [x] Read xHCI capability registers (CAPLENGTH, HCIVERSION, HCSPARAMS1-3, HCCPARAMS1)
- [x] Read doorbell + runtime register offsets (DBOFF, RTSOFF)
- [x] Read operational registers (USBCMD, USBSTS, PAGESIZE)
- [x] `[XHCI7b1] controller discovered` CI marker

### xHCI Controller Reset + Rings — ✅ Done (Phase 7b.2)
- [x] Controller halt and reset (`USBCMD.HCRST`)
- [x] DCBAA allocation and programming (`DCBAAP`)
- [x] Command ring allocation (256 TRBs + Link TRB with TC)
- [x] Event ring + ERST allocation (1 segment, 256 TRBs)
- [x] Interrupter 0 setup (`IMAN`, `IMOD`, `ERSTSZ`, `ERSTBA`, `ERDP`)
- [x] Controller start (`USBCMD.RS = 1`, verify HCH cleared)
- [x] `[XHCI7b2] reset + rings ready` CI marker

### xHCI Command Engine & Port Probing — ✅ Done (Phase 7b.3)
- [x] Command Ring submission engine (`xhci_send_command`) with cycle bit tracking and Link TRB wrap
- [x] Doorbell 0 ringing (`DBOFF + 0`)
- [x] Event Ring polling and acknowledgment via `ERDP` (with EHB)
- [x] `NO_OP` command execution test (TRB Type 23)
- [x] `ENABLE_SLOT` command execution (TRB Type 9) $\rightarrow$ allocates slot ID
- [x] Port status probing (`PORTSC` reading, power on `PORTSC.PP`)
- [x] USB connection detection (`PORTSC.CCS`) & speed negotiation detection (Full/Low/High/SuperSpeed)
- [x] Port Reset assertion (`PORTSC.PR`) and verification of port enablement (`PORTSC.PED`)
- [x] `[XHCI7b3] port reset + slot enabled` CI marker

### xHCI Device Enumeration & Control Transfers — ✅ Done (Phase 7b.4)
- [x] Input Context and Device Context allocation
- [x] Endpoint 0 Transfer Ring setup
- [x] `ADDRESS_DEVICE` command execution (TRB Type 11)
- [x] USB Control Transfer: `GET_DESCRIPTOR` request (Setup Stage $\rightarrow$ Data Stage $\rightarrow$ Status Stage)
- [x] USB Device Descriptor parsing (Vendor ID, Product ID, Device Class)
- [x] `[XHCI7b4] device addressed + descriptor parsed` CI marker

### AHCI / SATA Storage Driver — ✅ Done (Phase 7c)
- [x] AHCI HBA controller discovery (PCI Class 01/06/01 or Intel ICH9)
- [x] ABAR (BAR5) MMIO mapping
- [x] Global Host Control setup (`GHC.AE = 1`)
- [x] Ports Implemented (`PI`) enumeration (32 ports)
- [x] Port status detection (`SSTS.DET == 3`) and signature reading (`SIG_ATA` / `SIG_ATAPI`)
- [x] Port Command List and Received FIS structure allocation & port start (`PxCMD.ST | PxCMD.FRE`)
- [x] `[AHCI7c] controller initialized + ports scanned` CI marker

### NVMe Storage Driver — ✅ Done (Phase 7d)
- [x] NVMe PCIe controller discovery (PCI Class 01/08/02)
- [x] BAR0 64-bit MMIO mapping
- [x] Controller capabilities and version check (`CAP`, `VS`)
- [x] Admin Submission Queue (`ASQ`) & Admin Completion Queue (`ACQ`) allocation (64 entries each)
- [x] Controller configuration and enable (`CC.EN = 1`, wait for `CSTS.RDY = 1`)
- [x] Admin `IDENTIFY Controller` command execution & model / serial number parsing
- [x] `[NVME7d] controller initialized + admin queue ready` CI marker

### Intel High Definition Audio (HDA) — ✅ Done (Phase 7e)
- [x] Intel HDA audio controller discovery (PCI Class 04/03/00)
- [x] BAR0 64-bit MMIO mapping
- [x] Hardware controller reset sequence (`GCTL.CRST = 0` then `GCTL.CRST = 1`)
- [x] Codec discovery via `STATESTS`
- [x] CORB (Command Outbound Ring Buffer) and RIRB (Response Inbound Ring Buffer) setup and start
- [x] `[HDA7e] audio controller initialized + CORB/RIRB ready` CI marker

### GPU Driver Infrastructure — ✅ Done (Phase 7f)
Kernel services required by a GPU driver ([LumaGPUDriver](https://github.com/P1kaCat/LumaGPUDriver)).
Each step must add a CI marker and host tests, keep 23/23 existing markers on both
QEMU profiles and keep free pages equal before and after the tests.
- [x] 7f.1 Physically contiguous DMA allocation (multi-page, aligned, zeroed) and release
- [x] 7f.1 Device memory mapping with cache attributes (PAT entry 1 = write-combining, uncached registers)
  in a 1 GiB kernel MMIO window shared by every address space (supervisor only).
  `[DMA7f1]` boot self-test (alignment, zeroing, overlap, page accounting, PAT, WC/UC PTE bits and
  WC write visible through UC on the framebuffer) + host test of the page-run search
  (3000 randomized comparisons). Windows QEMU: both profiles 23/23, pages 7583 == 7583 / 7586 == 7586.
  Known limits: device memory below 4 GiB stays reachable through the write-back identity map
  (to restrict later); the window is allocated linearly; DMA pages come from the first 128 MiB.
- [x] 7f.2 PCI capability list walking (MSI, MSI-X, PCI Express, PCIe extended capabilities)
  and BAR size probing, including 64-bit BARs above 4 GiB
- [x] 7f.2 Multi-bus enumeration through PCIe ECAM (MCFG) and PCI-to-PCI bridges, validated on QEMU q35
  ACPI is parsed before PCI; ECAM buses are mapped uncached on demand; legacy 0xCF8 access remains
  the fallback. `[PCI7f2]` boot self-test (power-of-two, aligned BARs, at least one 64-bit BAR and one
  MSI-X device, ECAM/legacy agreement) + host test of BAR decoding and capability walks.
  Windows QEMU: both profiles 23/23 (ecam=off), pages 7577 == 7577 / 7580 == 7580; q35 test:
  ECAM on, NVMe and xHCI found behind two PCIe root ports, 6 extended capabilities.
- [x] 7f.3 MSI and MSI-X interrupts with vector allocation and handler registration
  Vectors 64-95 with `irq_vector_alloc` handlers and LAPIC EOI; MSI and MSI-X programming (MSI-X
  table mapped uncached, INTx disabled while enabled). `[MSI7f3]` boot self-tests: MSI programming
  read back and disabled on AHCI, and a real MSI-X interrupt from an NVMe admin completion
  (also behind a PCIe root port on q35). Windows QEMU: 23/23, pages 7575 == 7575.
- [x] 7f.4 Monotonic time API, spinlocks, wait queues and kernel worker threads
  TSC calibrated against PIT channel 2 (`time_ns`, `time_delay_us`, `time_sleep_ms`); deadlines
  use the TSC because emulated timer ticks can arrive in bursts. `spin_lock_irqsave` /
  `spin_unlock_irqrestore`, wait queues on the scheduler's SLEEPING state, `kthread_create` and a
  work queue served by a kernel worker thread (MAX_TASKS 8 -> 12). `[SYNC7f4]` boot self-test:
  lock interrupt state, busy wait, 100 ms sleep, wait timeout, three work items in order on the
  worker thread. Windows QEMU: 23/23, pages 7558 == 7558.
- [x] 7f.5 Firmware file loading from disk into non-contiguous physical pages
  `firmware_load` / `firmware_release` / `firmware_read` with index pages (up to 128 MiB, the whole
  page allocator); sequential VFS reads now resume from the last cluster instead of walking the
  chain from the start, and `vfs_size` reports the file size. `[FW7f5]` boot self-test on a
  generated FWTEST.BIN (196613 bytes, 49 pages): missing file, content, zeroed tail, reads across
  pages and at the end, all pages returned. Files stay limited by FAT32 and the root directory.
  Windows QEMU: 23/23, pages 7557 == 7557.

---

## Phase 8 — Networking
**Status: 🔄 In Progress**

- [x] Intel e1000 Gigabit Ethernet controller discovery (PCI 8086:100E)
- [x] BAR0 MMIO mapping & Link Up configuration (`CTRL.SLU = 1`)
- [x] Hardware MAC address reading (via `RAL0`/`RAH0` or `EERD` EEPROM)
- [x] RX Descriptor Ring allocation (32 descriptors of 2 KB buffers) & `RCTL` configuration
- [x] TX Descriptor Ring allocation (16 descriptors) & `TCTL` configuration
- [x] Ethernet packet transmission engine (`e1000_send_packet`)
- [x] Ethernet packet reception engine (`e1000_recv_packet`)
- [x] Test Ethernet frame transmission
- [x] `[E1000-8] ethernet controller initialized + MAC read` CI marker

### Network Stack (ARP + IPv4 + ICMP + UDP) — ✅ Done (Phase 8)
- [x] ARP: Cache ARP dynamique (ARP_CACHE_SIZE = 16 entrées)
- [x] ARP: Envoi automatique de requêtes *who-has* et réponse *is-at*
- [x] Ethernet II: dispatching ARP / IPv4 par EtherType
- [x] IPv4: Parsing et validation des en-têtes, calcul de checksum RFC 791
- [x] IPv4: Routage local (même sous-réseau) et passerelle par défaut QEMU (`10.0.2.2`)
- [x] ICMP: Répondeur automatique aux Echo Request (Ping entrant)
- [x] ICMP: Client Ping sortant (`icmp_ping()`) avec validation de l'écho
- [x] UDP: Encapsulation / décapsulation des datagrammes UDP
- [x] Test de connectivité automatique au démarrage (Ping `10.0.2.2`, UDP `10.0.2.3:53`)
- [x] `[NET8] network stack (ARP + IPv4 + ICMP + UDP) initialized` CI marker
- [ ] TCP: Three-way handshake, gestion des flux, fenêtrage
- [ ] DNS: Résolution de noms via UDP (Query A, AAAA)
- [ ] Userland networking API / sockets

---

## Phase 9 — Graphical Interface
**Status: 🔄 In Progress**

- [x] Phase 9.1: ASCII font renderer, transparent 8x8 cells, clipped writes
  (host guard/stride tests + QEMU screenshot + 23/23 local regressions).
- [x] Phase 9.2: text console, cursor, wrapping and scrolling
  (host tests for bounds/RGB/BGR/scrolling; QEMU initialization + 23/23).
- [x] Phase 9.3: existing Ring 3 shell writes to framebuffer and serial
  (local QEMU: help/backspace/pid/mem/cat/run/exit, scrolling, 23/23; Ubuntu CI PASS on `e2e8287`).

- [x] Interactive launcher keeps PS/2 keyboard available and uses separate NVMe image
  (Windows and Ubuntu QEMU profiles: 23/23, no page leak).
- [x] Framebuffer console (host + Windows/Ubuntu QEMU validated, no USB HID claim)
- [x] Phase 9.4: CPU 2D fills, rectangle outlines and overlapping rectangle copies
  (guarded host tests + existing console scroll + 23/23 local + Ubuntu CI PASS on `c2d4fdf`).
- [ ] 2D rendering (lines, sprites and inter-process surface sharing remain)
- [x] PS/2 keyboard and three-button mouse input (Windows/Ubuntu QEMU PASS on `a834ba3`)
- [ ] USB HID keyboard/mouse input
- [x] Software pointer with background restoration (host + Windows/Ubuntu QEMU PASS on `a834ba3`)
- [x] Phase 9.6: validated Ring 3 graphics-info query (local + Ubuntu CI, pointer checks)
- [x] Reusable process/address-space slots for compositor relaunch
  (eight execution cycles, 23/23 and no leak locally + Ubuntu CI on `b740106`).
- [x] Phase 9.7: isolated Ring 3 surface presentation and exclusive presenter
  (ABI v2; bounds/pointer checks, second-process rejection, 23/23 Ubuntu CI
  on `640a543`: [validation](https://github.com/P1kaCat/LumaOS/actions/runs/34234501512)).
- [x] Ring 3 keyboard/mouse event interface (local + Ubuntu QEMU and bounded queue tests PASS)
- [x] Inter-process surface sharing for application windows (bounded RW/RO views, local + Ubuntu QEMU PASS)
- [x] Minimal window foundations: position, dimensions, visibility and stacking
  in Ring 3; two-window demo, drag and occlusion tested in local + Ubuntu QEMU.
- [x] Isolated userspace compositor foundations (user-approved architecture):
  shared read-only client pixels, tiled ABI v2 presentation, two clean lifecycles
  and shell restoration validated locally + Ubuntu CI on `e19897f`:
  [Build & Test](https://github.com/P1kaCat/LumaOS/actions/runs/34342600948),
  23/23 on both profiles, free pages 7584 == 7584 / 7588 == 7588.
- [x] Explicit surface publication and bounded damage/ACK protocol (local + Ubuntu PASS)
- [x] Partial redraw, bounded dirty regions and exact full-frame reference comparison
- [x] Ring 3 hit testing, activation/z-order and focused client input routing
- [x] Two live Ring 3 applications with isolated surfaces and event queues
- [x] Full/partial redraw work counters (pixels and presentation calls; no FPS claim)
  Validated on `99f1b85`: local + Ubuntu QEMU 23/23 on both profiles, no page leak.
  [CI](https://github.com/P1kaCat/LumaOS/actions/runs/34373862946): pages
  7575 == 7575 / 7580 == 7580; 512 partial pixels versus 5963776 full pixels
  for eight 8x8 redraws, exact full/partial image equality.
- [x] Individual window closure and client disconnect/crash handling (local + Ubuntu CI checkpoint)
  CLOSE_REQUEST / explicit second-close termination, highest-visible focus fallback,
  bounded destruction damage, safe retained reader snapshots and generation checks.
  64 registry stress cycles + 10 two-client cycles per QEMU profile; 23/23 on both,
  pages 7611 == 7611 / 7628 == 7628 locally. Bounded queue-pressure recovery.
  Initial Ubuntu checkpoint: [CI](https://github.com/P1kaCat/LumaOS/actions/runs/42895819750)
  and xHCI PASS; 23/23 both profiles, pages 7576 == 7576 / 7580 == 7580.
- [ ] Controlled window/surface resizing
- [ ] LumaOS desktop

---

## Phase 10 — Gaming
**Status: 🔄 In progress**

- [x] Virtual GPU: QEMU virtio-gpu discovery, virtqueues and 2D scanout (first client of Phase 7f)
  Modern virtio-pci transport (vendor capabilities, feature negotiation, split control queue with
  its MSI-X vector), 2D commands: display info, resource creation, guest backing in DMA pages,
  transfer, scanout and flush. `[VGPU10]` marker; `tests/test_qemu_virtio_gpu.py` boots with a
  virtio-gpu next to VGA and checks a QEMU screen dump of the virtio head (1024x768, four colour
  bars, 6 MSI-X interrupts). Without the device the driver reports a clean skip.
- [ ] Graphics driver ([LumaGPUDriver](https://github.com/P1kaCat/LumaGPUDriver))
  - [ ] Shared GPU core: video memory, GPU job queue, display and presentation
  - [ ] NVIDIA module (GeForce GTX 16 to RTX 50), first boot needs a Turing or newer card
  - [ ] AMD and Intel modules
- [ ] Hardware acceleration of the compositor and console UI (CPU rendering kept as fallback)
- [ ] Graphics APIs: Direct3D 11 / 12 and Vulkan side by side (feasibility study first, see [vision](docs/vision.md))
- [ ] Gaming runtime
- [ ] Performance management
- [ ] Game Mode

---

## Phase 11 — Compatibility
**Status: ⬜ Not started**

- [ ] Full ELF support
- [ ] Application loader
- [ ] Minimal C library
- [ ] Linux compatibility layer
- [ ] Windows compatibility layer
- [ ] Progressive game support

---

## Phase 12 — Real Hardware
**Status: ⬜ Not started**

- [ ] Physical hardware boot
- [ ] ACPI
- [ ] APIC / SMP
- [ ] Modern interrupt handling
- [ ] Real GPU / audio / networking
- [ ] Progressive hardware support
