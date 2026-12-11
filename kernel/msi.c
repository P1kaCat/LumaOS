/* SPDX-License-Identifier: GPL-3.0-only */
/* msi.c — message-signalled interrupts: vectors, MSI and MSI-X (Phase 7f.3)
 *
 * Messages target the boot CPU's local APIC: address 0xFEE00000 | (APIC ID << 12),
 * data = vector (fixed delivery, edge triggered).
 */
#include "msi.h"
#include "apic.h"
#include "dma.h"
#include "pcicfg.h"

#define PCI_CMD_INTX_DISABLE 0x0400

static irq_vector_fn vector_fn[MSI_VECTOR_COUNT];
static void *vector_ctx[MSI_VECTOR_COUNT];
static uint8_t vector_used[MSI_VECTOR_COUNT];
static volatile uint64_t vector_hits[MSI_VECTOR_COUNT];

static uint64_t irq_save(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; pop %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(uint64_t flags) {
    if (flags & 0x200) __asm__ volatile ("sti" ::: "memory");
}

int irq_vector_alloc(irq_vector_fn fn, void *ctx) {
    uint64_t flags = irq_save();
    int vector = -1;
    for (int i = 0; i < MSI_VECTOR_COUNT; i++) {
        if (!vector_used[i]) {
            vector_used[i] = 1;
            vector_fn[i] = fn;
            vector_ctx[i] = ctx;
            vector_hits[i] = 0;
            vector = MSI_VECTOR_BASE + i;
            break;
        }
    }
    irq_restore(flags);
    return vector;
}

void irq_vector_free(int vector) {
    int i = vector - MSI_VECTOR_BASE;
    if (i < 0 || i >= MSI_VECTOR_COUNT) return;
    uint64_t flags = irq_save();
    vector_used[i] = 0;
    vector_fn[i] = 0;
    vector_ctx[i] = 0;
    irq_restore(flags);
}

uint64_t irq_vector_count(int vector) {
    int i = vector - MSI_VECTOR_BASE;
    return (i < 0 || i >= MSI_VECTOR_COUNT) ? 0 : vector_hits[i];
}

void msi_dispatch(uint8_t vector) {
    int i = vector - MSI_VECTOR_BASE;
    if (i >= 0 && i < MSI_VECTOR_COUNT) {
        vector_hits[i]++;
        if (vector_used[i] && vector_fn[i]) vector_fn[i](vector, vector_ctx[i]);
    }
    apic_eoi(0);
}

static uint32_t msi_address(void) {
    return 0xFEE00000u | ((uint32_t)lapic_get_id() << 12);
}

static void intx_disable(struct pci_device *dev, int off) {
    uint16_t cmd = pci_config_read16(dev->bus, dev->device, dev->func, PCI_OFFSET_COMMAND);
    if (off) cmd |= PCI_CMD_INTX_DISABLE; else cmd &= (uint16_t)~PCI_CMD_INTX_DISABLE;
    pci_config_write16(dev->bus, dev->device, dev->func, PCI_OFFSET_COMMAND, cmd);
}

/* ===== MSI ===== */

int pci_msi_enable(struct pci_device *dev, int vector) {
    if (!dev || !dev->cap_msi || vector < MSI_VECTOR_BASE || vector >= MSI_VECTOR_BASE + MSI_VECTOR_COUNT) return -1;
    uint8_t b = dev->bus, d = dev->device, f = dev->func, cap = dev->cap_msi;
    uint16_t ctrl = pci_config_read16(b, d, f, (uint8_t)(cap + 2));
    ctrl &= (uint16_t)~0x0071u;  /* disable, one message (MME = 0) */
    pci_config_write16(b, d, f, (uint8_t)(cap + 2), ctrl);
    int is64 = (ctrl & 0x0080) != 0;
    pci_config_write32(b, d, f, (uint8_t)(cap + 4), msi_address());
    if (is64) {
        pci_config_write32(b, d, f, (uint8_t)(cap + 8), 0);
        pci_config_write16(b, d, f, (uint8_t)(cap + 12), (uint16_t)vector);
    } else {
        pci_config_write16(b, d, f, (uint8_t)(cap + 8), (uint16_t)vector);
    }
    if (ctrl & 0x0100) {  /* per-vector masking: unmask message 0 */
        uint8_t mask_off = (uint8_t)(cap + (is64 ? 16 : 12));
        pci_config_write32(b, d, f, mask_off, pci_config_read32(b, d, f, mask_off) & ~1u);
    }
    intx_disable(dev, 1);
    pci_config_write16(b, d, f, (uint8_t)(cap + 2), (uint16_t)(ctrl | 0x0001));
    return 0;
}

void pci_msi_disable(struct pci_device *dev) {
    if (!dev || !dev->cap_msi) return;
    uint8_t cap = dev->cap_msi;
    uint16_t ctrl = pci_config_read16(dev->bus, dev->device, dev->func, (uint8_t)(cap + 2));
    pci_config_write16(dev->bus, dev->device, dev->func, (uint8_t)(cap + 2), (uint16_t)(ctrl & ~0x0001u));
    intx_disable(dev, 0);
}

/* ===== MSI-X ===== */

#define MSIX_CACHE 16
static struct pci_device *msix_dev[MSIX_CACHE];
static volatile uint32_t *msix_table[MSIX_CACHE];

int pci_msix_table_size(struct pci_device *dev) {
    if (!dev || !dev->cap_msix) return 0;
    uint16_t ctrl = pci_config_read16(dev->bus, dev->device, dev->func, (uint8_t)(dev->cap_msix + 2));
    return (ctrl & 0x07FF) + 1;
}

static volatile uint32_t *msix_map(struct pci_device *dev) {
    for (int i = 0; i < MSIX_CACHE; i++)
        if (msix_dev[i] == dev) return msix_table[i];
    uint32_t loc = pci_config_read32(dev->bus, dev->device, dev->func, (uint8_t)(dev->cap_msix + 4));
    int bir = loc & 7;
    if (bir > 5 || !dev->bar_size[bir] || (dev->bar_flags[bir] & PCI_BAR_IO)) return 0;
    uint64_t phys = dev->bar_base[bir] + (loc & ~7u);
    uint64_t size = (uint64_t)pci_msix_table_size(dev) * 16;
    if (!dev->bar_base[bir] || (loc & ~7u) + size > dev->bar_size[bir]) return 0;
    for (int i = 0; i < MSIX_CACHE; i++) {
        if (!msix_dev[i]) {
            volatile uint32_t *va = (volatile uint32_t *)mmio_map(phys, size, MMIO_UC);
            if (!va) return 0;
            msix_dev[i] = dev;
            msix_table[i] = va;
            return va;
        }
    }
    return 0;
}

static void msix_control(struct pci_device *dev, uint16_t set, uint16_t clear) {
    uint8_t off = (uint8_t)(dev->cap_msix + 2);
    uint16_t ctrl = pci_config_read16(dev->bus, dev->device, dev->func, off);
    pci_config_write16(dev->bus, dev->device, dev->func, off, (uint16_t)((ctrl | set) & ~clear));
}

int pci_msix_enable_entry(struct pci_device *dev, int entry, int vector) {
    if (!dev || !dev->cap_msix || vector < MSI_VECTOR_BASE || vector >= MSI_VECTOR_BASE + MSI_VECTOR_COUNT) return -1;
    if (entry < 0 || entry >= pci_msix_table_size(dev)) return -1;
    volatile uint32_t *table = msix_map(dev);
    if (!table) return -1;
    /* Enable with the function masked while the entry is written. */
    pci_enable_device(dev);
    intx_disable(dev, 1);
    msix_control(dev, 0xC000, 0);
    volatile uint32_t *e = table + entry * 4;
    e[3] |= 1;               /* mask the entry */
    e[0] = msi_address();    /* message address low */
    e[1] = 0;                /* message address high */
    e[2] = (uint32_t)vector; /* message data */
    e[3] &= ~1u;             /* unmask */
    msix_control(dev, 0, 0x4000);  /* clear the function mask */
    return 0;
}

void pci_msix_mask_entry(struct pci_device *dev, int entry, int masked) {
    if (!dev || entry < 0 || entry >= pci_msix_table_size(dev)) return;
    volatile uint32_t *table = msix_map(dev);
    if (!table) return;
    if (masked) table[entry * 4 + 3] |= 1; else table[entry * 4 + 3] &= ~1u;
}

void pci_msix_disable(struct pci_device *dev) {
    if (!dev || !dev->cap_msix) return;
    msix_control(dev, 0, 0x8000);
    intx_disable(dev, 0);
}

/* ===== Self-test: MSI capability programming (read back, no delivery) ===== */

#include "cpu.h"  /* serial_puts */

static void msi_noop(uint8_t vector, void *ctx) { (void)vector; (void)ctx; }

int msi_readback_selftest(void) {
    struct pci_device *dev = pci_find_class(0x01, 0x06, 0x01);           /* AHCI */
    if (!dev || !dev->cap_msi) dev = pci_find_class(0x04, 0x03, 0xFF);   /* HD Audio */
    if (!dev || !dev->cap_msi) { serial_puts("[!] MSI7f3 readback: no MSI-capable device\n"); return -1; }
    int vector = irq_vector_alloc(msi_noop, 0);
    if (vector < 0) { serial_puts("[!] MSI7f3 readback: no free vector\n"); return -1; }
    uint64_t flags = irq_save();
    int ok = pci_msi_enable(dev, vector) == 0;
    uint8_t cap = dev->cap_msi;
    uint16_t ctrl = pci_config_read16(dev->bus, dev->device, dev->func, (uint8_t)(cap + 2));
    uint32_t addr = pci_config_read32(dev->bus, dev->device, dev->func, (uint8_t)(cap + 4));
    uint16_t data = pci_config_read16(dev->bus, dev->device, dev->func, (uint8_t)(cap + ((ctrl & 0x80) ? 12 : 8)));
    uint16_t cmd = pci_config_read16(dev->bus, dev->device, dev->func, PCI_OFFSET_COMMAND);
    ok = ok && (ctrl & 1) && addr == msi_address() && data == (uint16_t)vector && (cmd & PCI_CMD_INTX_DISABLE);
    pci_msi_disable(dev);
    ctrl = pci_config_read16(dev->bus, dev->device, dev->func, (uint8_t)(cap + 2));
    ok = ok && !(ctrl & 1);
    irq_restore(flags);
    irq_vector_free(vector);
    if (!ok) { serial_puts("[!] MSI7f3 readback FAILED\n"); return -1; }
    serial_puts("[MSI7f3] MSI programming read back and disabled\n");
    return 0;
}
