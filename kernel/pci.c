/* SPDX-License-Identifier: GPL-3.0-only */
/* pci.c — PCI bus enumeration (Phase 7a.1)
 *
 * Read-only PCI configuration space access via I/O ports 0xCF8/0xCFC.
 * Phase 7f.2: every bus reachable through PCI-to-PCI bridges, ECAM (MCFG)
 * when the platform provides it, capability lists and BAR sizing.
 *
 * Config space access:
 *   outl(0xCF8, 0x80000000 | (bus<<16) | (dev<<11) | (func<<8) | (offset&0xFC))
 *   inl(0xCFC) → 32-bit value at that offset
 *
 * Multifunction detection:
 *   Header type byte (offset 0x0E), bit 7 = multifunction.
 *   If function 0 is not multifunction, skip functions 1-7.
 *
 * Absent device detection:
 *   Vendor ID 0xFFFF = no device at this BDF.
 *
 * Bounds:
 *   bus: fixed to 0 for now
 *   device: 0-31 (5 bits)
 *   function: 0-7 (3 bits)
 *   offset: 0-254, aligned to 4 for 32-bit reads
 *
 * All loops are bounded — no infinite loop possible.
 */
#include "pci.h"
#include "cpu.h"
#include "apic.h"
#include "acpi.h"  /* serial_puts, inb/outb, inl/outl */
#include "dma.h"   /* Phase 7f.2: mmio_map for ECAM */
#include "pcicfg.h"

/* ===== Device table ===== */
static struct pci_device pci_devices[PCI_MAX_DEVICES];
static int pci_num_devices = 0;

/* ===== Local helpers (kernel has no shared libc) ===== */

static char *uitoa(uint64_t n, char *buf) {
    if (!n) { buf[0]='0'; buf[1]=0; return buf; }
    char tmp[32]; int i=0;
    while (n) { tmp[i++]='0'+(n%10); n/=10; }
    int j=0; while (i) buf[j++]=tmp[--i]; buf[j]=0; return buf;
}

static char *uxtoa(uint64_t n, char *buf) {
    if (!n) { buf[0]='0'; buf[1]=0; return buf; }
    char tmp[32]; int i=0;
    const char *h="0123456789ABCDEF";
    while (n) { tmp[i++]=h[n&0xF]; n>>=4; }
    int j=0; while (i) buf[j++]=tmp[--i]; buf[j]=0; return buf;
}

/* Pad hex to N digits (for nice formatting) */
static char *uxtoa_pad(uint64_t n, char *buf, int width) {
    char tmp[32]; int i=0;
    const char *h="0123456789ABCDEF";
    if (!n) { tmp[i++]='0'; }
    while (n) { tmp[i++]=h[n&0xF]; n>>=4; }
    while (i < width) tmp[i++]='0';
    int j=0; while (i) buf[j++]=tmp[--i]; buf[j]=0; return buf;
}

/* ===== Config space access ===== */

static uint32_t legacy_addr(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    return 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)dev << 11)
         | ((uint32_t)func << 8) | ((uint32_t)offset & 0xFCu);
}

static uint32_t legacy_read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    outl(PCI_CONFIG_ADDR, legacy_addr(bus, dev, func, offset));
    return inl(PCI_CONFIG_DATA);
}

static void legacy_write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset, uint32_t val) {
    outl(PCI_CONFIG_ADDR, legacy_addr(bus, dev, func, offset));
    outl(PCI_CONFIG_DATA, val);
}

/* Phase 7f.2: PCIe ECAM (memory-mapped configuration, ACPI MCFG). Each bus is
 * mapped uncached (1 MiB) in the kernel MMIO window on first use. */
static uint64_t ecam_base;
static uint8_t  ecam_start, ecam_end;
static int      ecam_on;
static volatile uint8_t *ecam_bus_va[256];

static volatile uint8_t *ecam_ptr(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset) {
    if (!ecam_on || bus < ecam_start || bus > ecam_end) return 0;
    if (!ecam_bus_va[bus]) {
        void *va = mmio_map(ecam_base + ((uint64_t)bus << 20), 1u << 20, MMIO_UC);
        if (!va) return 0;
        ecam_bus_va[bus] = (volatile uint8_t *)va;
    }
    return ecam_bus_va[bus] + (((uint32_t)dev & 31u) << 15) + (((uint32_t)func & 7u) << 12)
         + ((uint32_t)offset & 0xFFCu);
}

static void pci_ecam_init(void) {
    ecam_on = 0;
    if (!g_acpi_mcfg) return;
    uint8_t *p = (uint8_t *)g_acpi_mcfg + sizeof(struct acpi_mcfg);
    uint8_t *end = (uint8_t *)g_acpi_mcfg + g_acpi_mcfg->header.length;
    for (int n = 0; n < 16 && p + 16 <= end; n++, p += 16) {
        struct acpi_mcfg_allocation *a = (struct acpi_mcfg_allocation *)p;
        if (a->base_address && a->pci_segment_group == 0 && a->start_bus_number <= a->end_bus_number) {
            ecam_base = a->base_address;  /* address of bus 0 in this segment */
            ecam_start = a->start_bus_number;
            ecam_end = a->end_bus_number;
            ecam_on = 1;
            return;
        }
    }
}

int pci_ecam_enabled(void) { return ecam_on; }

uint32_t pci_config_read32_ext(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset) {
    volatile uint8_t *p = ecam_ptr(bus, dev, func, offset);
    if (p) return *(volatile uint32_t *)p;
    if (offset > 0xFF) return 0xFFFFFFFFu;
    return legacy_read32(bus, dev, func, (uint8_t)offset);
}

void pci_config_write32_ext(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset, uint32_t val) {
    volatile uint8_t *p = ecam_ptr(bus, dev, func, offset);
    if (p) { *(volatile uint32_t *)p = val; return; }
    if (offset <= 0xFF) legacy_write32(bus, dev, func, (uint8_t)offset, val);
}

uint32_t pci_config_read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    return pci_config_read32_ext(bus, dev, func, offset);
}

uint16_t pci_config_read16(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    uint32_t val = pci_config_read32(bus, dev, func, offset);
    return (uint16_t)((val >> ((offset & 2) * 8)) & 0xFFFF);
}

uint8_t pci_config_read8(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    uint32_t val = pci_config_read32(bus, dev, func, offset);
    return (uint8_t)((val >> ((offset & 3) * 8)) & 0xFF);
}

/* ===== Config space write ===== */

void pci_config_write16(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset, uint16_t val) {
    /* For 16-bit write, read-modify-write the 32-bit dword */
    uint32_t cur = pci_config_read32(bus, dev, func, offset);
    uint32_t shift = (offset & 2) * 8;
    uint32_t mask = 0xFFFFu << shift;
    pci_config_write32_ext(bus, dev, func, offset, (cur & ~mask) | ((uint32_t)val << shift));
}

void pci_config_write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset, uint32_t val) {
    pci_config_write32_ext(bus, dev, func, offset, val);
}

void pci_enable_device(struct pci_device *dev) {
    /* Read current command register */
    uint16_t cmd = pci_config_read16(dev->bus, dev->device, dev->func, PCI_OFFSET_COMMAND);
    /* Enable Memory Space + Bus Master + I/O Space */
    cmd |= (PCI_CMD_MEMORY_SPACE | PCI_CMD_BUS_MASTER | PCI_CMD_IO_SPACE);
    pci_config_write16(dev->bus, dev->device, dev->func, PCI_OFFSET_COMMAND, cmd);
}

/* ===== Class name lookup ===== */

static const char *pci_class_name(uint8_t base_class) {
    switch (base_class) {
        case 0x00: return "Unclassified";
        case 0x01: return "Mass storage";
        case 0x02: return "Network";
        case 0x03: return "Display";
        case 0x04: return "Multimedia";
        case 0x05: return "Memory";
        case 0x06: return "Bridge";
        case 0x07: return "Comms";
        case 0x08: return "Peripheral";
        case 0x09: return "Input";
        case 0x0A: return "Docking";
        case 0x0B: return "Processor";
        case 0x0C: return "Serial bus";
        case 0x0D: return "Wireless";
        case 0x0E: return "I2O";
        case 0x0F: return "Satellite";
        case 0x10: return "Encryption";
        case 0x11: return "DSP";
        case 0xFF: return "Unknown";
        default:   return "Reserved";
    }
}

/* ===== Serial printer for one device ===== */

static void pci_print_device(const struct pci_device *d) {
    char buf[16];
    serial_puts("[PCI] ");
    serial_puts(uxtoa_pad(d->bus, buf, 2)); serial_puts(":");
    serial_puts(uxtoa_pad(d->device, buf, 2)); serial_puts(".");
    serial_puts(uxtoa(d->func, buf));
    serial_puts(" vendor=");
    serial_puts(uxtoa_pad(d->vendor, buf, 4));
    serial_puts(" device=");
    serial_puts(uxtoa_pad(d->device_id, buf, 4));
    serial_puts(" class=");
    serial_puts(uxtoa_pad(d->base_class, buf, 2));
    serial_puts("/");
    serial_puts(uxtoa_pad(d->subclass, buf, 2));
    serial_puts("/");
    serial_puts(uxtoa_pad(d->prog_if, buf, 2));
    serial_puts(" [");
    serial_puts(pci_class_name(d->base_class));
    serial_puts("]");
    if (d->header_type & PCI_HEADER_MULTIFUNC)
        serial_puts(" (multifunc)");
    if (d->irq_pin) {
        serial_puts(" IRQpin");
        serial_puts(uitoa(d->irq_pin, buf));
        serial_puts(" line");
        serial_puts(uitoa(d->irq_line, buf));
    }
    if (d->cap_msi) serial_puts(" MSI");
    if (d->cap_msix) serial_puts(" MSI-X");
    if (d->cap_pcie) serial_puts(" PCIe");
    serial_puts("\n");
    for (int i = 0; i < 6; i++) {
        if (!d->bar_size[i]) continue;
        serial_puts("      BAR"); serial_puts(uitoa(i, buf));
        serial_puts(d->bar_flags[i] & PCI_BAR_IO ? " io  0x" : " mem 0x");
        serial_puts(uxtoa(d->bar_base[i], buf));
        serial_puts(" size 0x"); serial_puts(uxtoa(d->bar_size[i], buf));
        if (d->bar_flags[i] & PCI_BAR_64) serial_puts(" 64-bit");
        if (d->bar_flags[i] & PCI_BAR_PREFETCH) serial_puts(" prefetch");
        serial_puts("\n");
    }
}

/* ===== Enumeration ===== */

/* Check if a device is present at the given bus/device/function. */
static int pci_probe(uint8_t bus, uint8_t dev, uint8_t func) {
    return pci_config_read16(bus, dev, func, PCI_OFFSET_VENDOR) != PCI_VENDOR_INVALID;
}

/* ===== Phase 7f.2: BAR sizing and capabilities ===== */

static uint8_t cfg_image[4096];  /* configuration image of the device being read */

static void pci_size_bars(struct pci_device *d) {
    for (int i = 0; i < 6; i++) { d->bar_base[i] = 0; d->bar_size[i] = 0; d->bar_flags[i] = 0; }
    if (!d->num_bars) return;
    uint8_t bus = d->bus, dev = d->device, func = d->func;
    uint64_t rflags;
    __asm__ volatile ("pushfq; pop %0; cli" : "=r"(rflags) : : "memory");
    /* Decoding is disabled while a BAR holds all ones, then restored. */
    uint16_t cmd = pci_config_read16(bus, dev, func, PCI_OFFSET_COMMAND);
    pci_config_write16(bus, dev, func, PCI_OFFSET_COMMAND, cmd & ~(PCI_CMD_IO_SPACE | PCI_CMD_MEMORY_SPACE));
    for (int i = 0; i < d->num_bars; i++) {
        uint8_t off = (uint8_t)(PCI_OFFSET_BAR0 + i * 4);
        uint32_t lo = d->bars[i];
        int io = lo & 1;
        int is64 = !io && ((lo >> 1) & 3) == 2 && i + 1 < d->num_bars;
        pci_config_write32(bus, dev, func, off, 0xFFFFFFFFu);
        uint32_t mlo = pci_config_read32(bus, dev, func, off);
        pci_config_write32(bus, dev, func, off, lo);
        uint32_t hi = 0, mhi = 0;
        if (is64) {
            hi = d->bars[i + 1];
            pci_config_write32(bus, dev, func, (uint8_t)(off + 4), 0xFFFFFFFFu);
            mhi = pci_config_read32(bus, dev, func, (uint8_t)(off + 4));
            pci_config_write32(bus, dev, func, (uint8_t)(off + 4), hi);
        }
        uint64_t size = pcicfg_bar_size(mlo, mhi, io, is64);
        if (size) {
            d->bar_size[i] = size;
            d->bar_base[i] = io ? (uint64_t)(lo & ~0x3u) : ((uint64_t)(lo & ~0xFu) | ((uint64_t)hi << 32));
            d->bar_flags[i] = (uint8_t)((io ? PCI_BAR_IO : 0) | (is64 ? PCI_BAR_64 : 0)
                                       | (!io && (lo & 8) ? PCI_BAR_PREFETCH : 0));
        }
        if (is64) { d->bar_flags[i + 1] = PCI_BAR_UPPER; i++; }
    }
    pci_config_write16(bus, dev, func, PCI_OFFSET_COMMAND, cmd);
    if (rflags & 0x200) __asm__ volatile ("sti" ::: "memory");
}

static void pci_read_caps(struct pci_device *d) {
    int limit = ecam_ptr(d->bus, d->device, d->func, 0) ? 4096 : 256;
    for (int off = 0; off < 4096; off += 4) {
        uint32_t v = off < limit ? pci_config_read32_ext(d->bus, d->device, d->func, (uint16_t)off) : 0;
        cfg_image[off] = (uint8_t)v; cfg_image[off + 1] = (uint8_t)(v >> 8);
        cfg_image[off + 2] = (uint8_t)(v >> 16); cfg_image[off + 3] = (uint8_t)(v >> 24);
    }
    d->cap_msi = (uint8_t)pcicfg_find_cap(cfg_image, PCI_CAP_ID_MSI);
    d->cap_msix = (uint8_t)pcicfg_find_cap(cfg_image, PCI_CAP_ID_MSIX);
    d->cap_pcie = (uint8_t)pcicfg_find_cap(cfg_image, PCI_CAP_ID_PCIE);
    d->ext_caps = limit == 4096 ? (uint16_t)pcicfg_count_ext_caps(cfg_image) : 0;
}

int pci_find_capability(const struct pci_device *dev, uint8_t cap_id) {
    for (int off = 0; off < 256; off += 4) {
        uint32_t v = pci_config_read32(dev->bus, dev->device, dev->func, (uint8_t)off);
        cfg_image[off] = (uint8_t)v; cfg_image[off + 1] = (uint8_t)(v >> 8);
        cfg_image[off + 2] = (uint8_t)(v >> 16); cfg_image[off + 3] = (uint8_t)(v >> 24);
    }
    return pcicfg_find_cap(cfg_image, cap_id);
}

/* Read and store a single PCI device's config into the table slot. */
static void pci_read_device(struct pci_device *d, uint8_t bus, uint8_t dev, uint8_t func) {
    d->bus        = bus;
    d->device     = dev;
    d->func       = func;
    d->vendor     = pci_config_read16(bus, dev, func, PCI_OFFSET_VENDOR);
    d->device_id  = pci_config_read16(bus, dev, func, PCI_OFFSET_DEVICE);
    d->prog_if    = pci_config_read8(bus, dev, func, 0x09);
    d->subclass   = pci_config_read8(bus, dev, func, 0x0A);
    d->base_class = pci_config_read8(bus, dev, func, 0x0B);
    d->header_type = pci_config_read8(bus, dev, func, PCI_OFFSET_HEADER);
    d->irq_line   = pci_config_read8(bus, dev, func, PCI_OFFSET_IRQ_LINE);
    d->irq_pin    = pci_config_read8(bus, dev, func, PCI_OFFSET_IRQ_PIN);

    /* Read BARs based on header type (low 2 bits, mask off multifunction bit) */
    uint8_t ht = d->header_type & 0x7F;
    if (ht == PCI_HEADER_NORMAL) {
        d->num_bars = 6;
        for (int b = 0; b < 6; b++)
            d->bars[b] = pci_config_read32(bus, dev, func, PCI_OFFSET_BAR0 + b * 4);
    } else if (ht == PCI_HEADER_BRIDGE) {
        d->num_bars = 2;
        d->bars[0] = pci_config_read32(bus, dev, func, PCI_OFFSET_BAR0);
        d->bars[1] = pci_config_read32(bus, dev, func, PCI_OFFSET_BAR0 + 4);
        for (int b = 2; b < 6; b++) d->bars[b] = 0;
    } else {
        /* CardBus or unknown — no BARs */
        d->num_bars = 0;
        for (int b = 0; b < 6; b++) d->bars[b] = 0;
    }
    pci_size_bars(d);
    pci_read_caps(d);
}

static uint8_t bus_seen[32];
static int pci_buses, pci_bridges, pci_table_full;

static void pci_scan_bus(uint8_t bus, int depth);

static void pci_add_function(uint8_t bus, uint8_t dev, uint8_t func, int depth) {
    if (pci_num_devices >= PCI_MAX_DEVICES) { pci_table_full = 1; return; }
    struct pci_device *d = &pci_devices[pci_num_devices];
    pci_read_device(d, bus, dev, func);
    pci_num_devices++;
    pci_print_device(d);
    if ((d->header_type & 0x7F) == PCI_HEADER_BRIDGE) {
        pci_bridges++;
        uint8_t secondary = pci_config_read8(bus, dev, func, 0x19);
        if (secondary > bus && depth < 8) pci_scan_bus(secondary, depth + 1);
    }
}

static void pci_scan_bus(uint8_t bus, int depth) {
    if (bus_seen[bus / 8] & (1u << (bus % 8))) return;
    bus_seen[bus / 8] |= (uint8_t)(1u << (bus % 8));
    pci_buses++;
    for (int dev = 0; dev < 32; dev++) {
        if (!pci_probe(bus, (uint8_t)dev, 0)) continue;
        uint8_t ht = pci_config_read8(bus, (uint8_t)dev, 0, PCI_OFFSET_HEADER);
        int max_func = (ht & PCI_HEADER_MULTIFUNC) ? 8 : 1;
        for (int func = 0; func < max_func; func++) {
            if (func > 0 && !pci_probe(bus, (uint8_t)dev, (uint8_t)func)) continue;
            pci_add_function(bus, (uint8_t)dev, (uint8_t)func, depth);
        }
    }
}

static void pci_selftest(void) {
    char buf[16];
    int bad = 0, bar64 = 0, msi = 0, msix = 0, pcie = 0, ext = 0, behind = 0;
    for (int n = 0; n < pci_num_devices; n++) {
        const struct pci_device *d = &pci_devices[n];
        if (d->bus) behind++;
        msi += d->cap_msi != 0; msix += d->cap_msix != 0; pcie += d->cap_pcie != 0;
        ext += d->ext_caps;
        for (int i = 0; i < 6; i++) {
            uint64_t size = d->bar_size[i];
            if (!size) continue;
            int io = d->bar_flags[i] & PCI_BAR_IO;
            if (size & (size - 1)) bad++;               /* power of two */
            if (d->bar_base[i] & (size - 1)) bad++;      /* naturally aligned */
            if (size < (io ? 4u : 16u)) bad++;
            if (d->bar_flags[i] & PCI_BAR_64) bar64++;
        }
    }
    if (ecam_on && pci_config_read32_ext(0, 0, 0, 0) != legacy_read32(0, 0, 0, 0)) bad++;
    if (pci_table_full || bad || !bar64 || !msix) {
        serial_puts("[!] PCI7f2 self-test FAILED: invalid=");
        serial_puts(uitoa((uint64_t)bad, buf));
        serial_puts(pci_table_full ? " table-full" : "");
        serial_puts(" bar64="); serial_puts(uitoa((uint64_t)bar64, buf));
        serial_puts(" msix="); serial_puts(uitoa((uint64_t)msix, buf));
        serial_puts("\n");
        return;
    }
    serial_puts("[PCI7f2] caps + BAR sizing OK: buses="); serial_puts(uitoa((uint64_t)pci_buses, buf));
    serial_puts(" bridges="); serial_puts(uitoa((uint64_t)pci_bridges, buf));
    serial_puts(" behind-bridge="); serial_puts(uitoa((uint64_t)behind, buf));
    serial_puts(" bar64="); serial_puts(uitoa((uint64_t)bar64, buf));
    serial_puts(" msi="); serial_puts(uitoa((uint64_t)msi, buf));
    serial_puts(" msix="); serial_puts(uitoa((uint64_t)msix, buf));
    serial_puts(" pcie="); serial_puts(uitoa((uint64_t)pcie, buf));
    serial_puts(" ext-caps="); serial_puts(uitoa((uint64_t)ext, buf));
    serial_puts(ecam_on ? " ecam=on\n" : " ecam=off\n");
}

void pci_init(void) {
    char buf[16];
    serial_puts("[PCI] Bus enumeration started\n");
    pci_num_devices = 0;
    pci_buses = pci_bridges = pci_table_full = 0;
    for (int i = 0; i < 32; i++) bus_seen[i] = 0;
    pci_ecam_init();
    if (ecam_on) serial_puts("[PCI] configuration access: ECAM (MCFG)\n");
    else serial_puts("[PCI] configuration access: legacy 0xCF8/0xCFC\n");

    pci_scan_bus(0, 0);
    if (pci_table_full) {
        serial_puts("[!] PCI: device table full (max ");
        serial_puts(uitoa(PCI_MAX_DEVICES, buf));
        serial_puts(")\n");
    }

    serial_puts("[PCI7] devices: ");
    serial_puts(uitoa(pci_num_devices, buf));
    serial_puts("\n");
    pci_selftest();
}

/* ===== Search API ===== */

struct pci_device *pci_find_device(uint16_t vendor, uint16_t device_id) {
    for (int i = 0; i < pci_num_devices; i++) {
        if (pci_devices[i].vendor == vendor && pci_devices[i].device_id == device_id)
            return &pci_devices[i];
    }
    return 0;
}

struct pci_device *pci_find_class(uint8_t base_class, uint8_t subclass, uint8_t prog_if) {
    for (int i = 0; i < pci_num_devices; i++) {
        if (pci_devices[i].base_class == base_class &&
            (subclass == 0xFF || pci_devices[i].subclass == subclass) &&
            (prog_if  == 0xFF || pci_devices[i].prog_if  == prog_if))
            return &pci_devices[i];
    }
    return 0;
}

const struct pci_device *pci_device_at(int index) {
    if (index < 0 || index >= pci_num_devices) return 0;
    return &pci_devices[index];
}

int pci_device_count(void) {
    return pci_num_devices;
}

/* ===== Phase 7a.4: PCI Interrupt Routing ===== */

/* PIIX3 ISA bridge: bus 0, device 1, function 0 */
#define PIIX3_BUS   0
#define PIIX3_DEV   1
#define PIIX3_FUNC  0

static const char *pirq_name(int idx) {
    static const char names[4] = {'A', 'B', 'C', 'D'};
    if (idx >= 0 && idx < 4) return &names[idx];
    return "?";
}

/* Print a single char via serial_puts */
static void serial_putc2(char c) {
    char s[2]; s[0] = c; s[1] = 0;
    serial_puts(s);
}

void pci_irq_init(void) {
    char buf[16];

    serial_puts("\n[*] Configuring PCI interrupt routing...\n");

    /* --- 1. Read PIIX3 PIRQ routing registers --- */
    uint8_t pirq_regs[4];
    pirq_regs[0] = pci_config_read8(PIIX3_BUS, PIIX3_DEV, PIIX3_FUNC, PIIX3_PIRQA_OFFSET);
    pirq_regs[1] = pci_config_read8(PIIX3_BUS, PIIX3_DEV, PIIX3_FUNC, PIIX3_PIRQB_OFFSET);
    pirq_regs[2] = pci_config_read8(PIIX3_BUS, PIIX3_DEV, PIIX3_FUNC, PIIX3_PIRQC_OFFSET);
    pirq_regs[3] = pci_config_read8(PIIX3_BUS, PIIX3_DEV, PIIX3_FUNC, PIIX3_PIRQD_OFFSET);

    serial_puts("  PIIX3 PIRQ routing:\n");
    for (int i = 0; i < 4; i++) {
        uint8_t r = pirq_regs[i];
        serial_puts("    PIRQ");
        serial_putc2(pirq_name(i)[0]);
        if (r & 0x80) {
            serial_puts(" = disabled\n");
        } else {
            serial_puts(" -> ISA IRQ ");
            serial_puts(uitoa(r & 0x0F, buf));
            serial_puts("\n");
        }
    }

    /* --- 2. Get destination LAPIC ID --- */
    uint8_t dest_apic_id = lapic_get_id();
    if (g_acpi_lapic_found)
        dest_apic_id = g_acpi_lapic_apic_id;

    /* --- 3. Configure I/O APIC for PCI GSI 16-19 ---
     * On QEMU i440FX, PIIX3 PIRQA-PIRQD are connected to I/O APIC
     * pins 16-19. PCI interrupts are active-low, level-triggered
     * (unlike ISA which is active-high, edge-triggered).
     *
     * All entries are masked — no PCI device drivers yet.
     * Future drivers will unmask their GSI when registering a handler.
     */
    for (int pirq = 0; pirq < PCI_NUM_PIRQ; pirq++) {
        uint8_t gsi = (uint8_t)(PCI_GSI_BASE + pirq);
        uint8_t vector = (uint8_t)(PCI_IRQ_VECTOR_BASE + pirq);

        /* PCI interrupts: active-low, level-triggered, masked */
        apic_route_irq(gsi, vector, dest_apic_id, 1, 1, 1 /* masked */);
    }

    serial_puts("  [+] I/O APIC GSI 16-19 configured (PCI, active-low, level)\n");

    /* --- 4. Map each PCI device to its PIRQ/GSI/vector --- */
    serial_puts("  PCI interrupt routing table:\n");

    int num_routed = 0;
    for (int i = 0; i < pci_num_devices; i++) {
        struct pci_device *d = &pci_devices[i];
        if (d->irq_pin == 0) continue;  /* no interrupt pin */

        /* Calculate PIRQ index from slot and pin */
        int pirq_idx = pci_pirq_index(d->device, d->irq_pin);
        uint8_t gsi = (uint8_t)(PCI_GSI_BASE + pirq_idx);
        uint8_t vector = (uint8_t)(PCI_IRQ_VECTOR_BASE + pirq_idx);
        uint8_t isa_irq_from_pirq = pirq_regs[pirq_idx] & 0x0F;

        serial_puts("    ");
        serial_puts(uxtoa_pad(d->bus, buf, 2)); serial_puts(":");
        serial_puts(uxtoa_pad(d->device, buf, 2)); serial_puts(".");
        serial_puts(uitoa(d->func, buf));
        serial_puts(" INT");
        serial_putc2(pirq_name(pirq_idx)[0]);
        serial_puts(" -> PIRQ");
        serial_putc2(pirq_name(pirq_idx)[0]);
        serial_puts(" -> GSI ");
        serial_puts(uitoa(gsi, buf));
        serial_puts(" -> vec ");
        serial_puts(uitoa(vector, buf));
        serial_puts(" (line=");
        serial_puts(uitoa(d->irq_line, buf));
        serial_puts(", PIRQ->ISA ");
        serial_puts(uitoa(isa_irq_from_pirq, buf));
        serial_puts(")\n");

        num_routed++;
    }

    serial_puts("  [+] ");
    serial_puts(uitoa(num_routed, buf));
    serial_puts(" PCI devices routed\n");

    serial_puts("[PCI7a4] IRQ routing OK\n");
}
