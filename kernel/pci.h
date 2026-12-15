/* SPDX-License-Identifier: GPL-3.0-only */
/* pci.h — PCI bus enumeration (Phase 7a.1)
 *
 * Read-only PCI configuration space access via I/O ports 0xCF8/0xCFC.
 * Enumerates bus 0, devices 0-31, functions 0-7 (multifunction-aware).
 *
 * This is strictly read-only: no device configuration, no IRQ routing,
 * no BAR writing. Future drivers use the pci_device table to discover
 * hardware.
 */
#ifndef LUMAOS_PCI_H
#define LUMAOS_PCI_H

#include <stdint.h>

/* ===== Config space I/O ports ===== */
#define PCI_CONFIG_ADDR  0xCF8
#define PCI_CONFIG_DATA  0xCFC

/* ===== Capacity =====
 * QEMU i440FX typically exposes ~10-15 devices, but bus 0 can have
 * up to 32 devices × 8 functions = 256 functions. We set a generous
 * limit to avoid silently dropping devices on more complex setups. */
#define PCI_MAX_DEVICES 64

/* ===== Config space offsets ===== */
#define PCI_OFFSET_VENDOR    0x00  /* 16-bit */
#define PCI_OFFSET_DEVICE    0x02  /* 16-bit */
#define PCI_OFFSET_CLASS     0x08  /* 8-bit prog_if at 0x09, subclass at 0x0A, class at 0x0B */
#define PCI_OFFSET_HEADER    0x0E  /* 8-bit */
#define PCI_OFFSET_BAR0      0x10  /* 32-bit, BAR0-BAR5 at 0x10-0x24 */
#define PCI_OFFSET_IRQ_LINE  0x3C  /* 8-bit */
#define PCI_OFFSET_IRQ_PIN   0x3D  /* 8-bit */

/* ===== Header types ===== */
#define PCI_HEADER_NORMAL    0x00
#define PCI_HEADER_BRIDGE    0x01
#define PCI_HEADER_CARDBUS   0x02
#define PCI_HEADER_MULTIFUNC 0x80  /* bit 7 = multifunction */

/* PCI Command register bits (offset 0x04, 16-bit) */
#define PCI_CMD_IO_SPACE       0x0001
#define PCI_CMD_MEMORY_SPACE    0x0002
#define PCI_CMD_BUS_MASTER      0x0004

/* PCI Status register (offset 0x06, 16-bit) */
#define PCI_OFFSET_COMMAND      0x04

/* ===== Invalid vendor ID (no device at this BDF) ===== */
#define PCI_VENDOR_INVALID   0xFFFF

/* ===== PCI device structure ===== */
struct pci_device {
    uint8_t  bus;
    uint8_t  device;
    uint8_t  func;
    uint16_t vendor;
    uint16_t device_id;
    uint8_t  base_class;
    uint8_t  subclass;
    uint8_t  prog_if;
    uint8_t  header_type;   /* raw header type (includes multifunction bit) */
    uint32_t bars[6];       /* raw BAR values (0 = unused) */
    uint8_t  num_bars;      /* number of valid BARs (6 for normal, 2 for bridge) */
    uint8_t  irq_line;      /* IRQ line (from config space, not routed yet) */
    uint8_t  irq_pin;       /* IRQ pin: 0=none, 1=INTA, 2=INTB, 3=INTC, 4=INTD */
    /* Phase 7f.2: decoded BARs and capabilities */
    uint64_t bar_base[6];   /* decoded base address (0 = unassigned or unused) */
    uint64_t bar_size[6];   /* size from BAR sizing (0 = unimplemented) */
    uint8_t  bar_flags[6];  /* PCI_BAR_* flags from pcicfg.h */
    uint8_t  cap_msi;       /* config offset of the MSI capability, 0 = absent */
    uint8_t  cap_msix;      /* config offset of the MSI-X capability, 0 = absent */
    uint8_t  cap_pcie;      /* config offset of the PCI Express capability, 0 = absent */
    uint16_t ext_caps;      /* PCIe extended capabilities found (ECAM only) */
};

/* ===== API ===== */

/* Read 32 bits from PCI config space at the given BDF offset. */
uint32_t pci_config_read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset);

/* Read 16 bits from PCI config space at the given BDF offset. */
uint16_t pci_config_read16(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset);

/* Read 8 bits from PCI config space at the given BDF offset. */
uint8_t pci_config_read8(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset);

/* Write 16/32 bits to PCI config space at the given BDF offset. */
void pci_config_write16(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset, uint16_t val);
void pci_config_write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset, uint32_t val);

/* Enable a PCI device: set Command register (Memory Space + Bus Master + I/O Space).
 * Also clears any PCI error status bits in the Status register. */
void pci_enable_device(struct pci_device *dev);

/* Initialize PCI: enumerate bus 0 and populate the device table. */
void pci_init(void);

/* Find a device by vendor and device ID. Returns NULL if not found. */
struct pci_device *pci_find_device(uint16_t vendor, uint16_t device_id);

/* Find a device by class/subclass/prog_if.
 * Pass 0xFF for any field to wildcard it.
 * Returns NULL if not found. */
struct pci_device *pci_find_class(uint8_t base_class, uint8_t subclass, uint8_t prog_if);

/* Get number of detected PCI devices. */
int pci_device_count(void);

/* Phase 7f.2: extended configuration space (offsets up to 0xFFF through ECAM;
 * returns 0xFFFFFFFF beyond 0xFF without ECAM) and capability lookup. */
uint32_t pci_config_read32_ext(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset);
void pci_config_write32_ext(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset, uint32_t val);
int pci_ecam_enabled(void);
int pci_find_capability(const struct pci_device *dev, uint8_t cap_id);
/* Read-only access to an enumerated snapshot; NULL for an invalid index.
 * The table is owned by PCI enumeration and remains valid until pci_init(). */
const struct pci_device *pci_device_at(int index);

/* ===== Phase 7a.4: PCI Interrupt Routing ===== */

/* PIIX3 PIRQ routing registers (config offset 0x60-0x63)
 * Each maps a PIRQ pin (A-D) to an ISA IRQ (0-15) or 0x80=disabled.
 * Read from the ISA bridge at bus 0, device 1, function 0.
 */
#define PIIX3_PIRQA_OFFSET  0x60
#define PIIX3_PIRQB_OFFSET  0x61
#define PIIX3_PIRQC_OFFSET  0x62
#define PIIX3_PIRQD_OFFSET  0x63

/* INT pin names */
#define PCI_INTA  1
#define PCI_INTB  2
#define PCI_INTC  3
#define PCI_INTD  4

/* Calculate PIRQ index (0=A, 1=B, 2=C, 3=D) from slot and INT pin.
 * Standard PCI swizzle: PIRQ = (slot + pin - 1) % 4 */
static inline int pci_pirq_index(uint8_t slot, uint8_t pin) {
    return (int)((slot + pin - 1) % 4);
}

/* Initialize PCI interrupt routing through the I/O APIC.
 * Must be called after pci_init() and apic_init().
 * Reads PIIX3 PIRQ registers, maps PCI devices → PIRQ → GSI → vector,
 * and configures I/O APIC redirection entries (masked, since no
 * PCI device drivers yet). */
void pci_irq_init(void);

#endif /* LUMAOS_PCI_H */
