/* SPDX-License-Identifier: GPL-3.0-only */
/* pcicfg.h — pure helpers over PCI configuration space images (Phase 7f.2) */
#ifndef LUMAOS_PCICFG_H
#define LUMAOS_PCICFG_H

#include <stdint.h>

#define PCI_CAP_ID_MSI     0x05
#define PCI_CAP_ID_PCIE    0x10
#define PCI_CAP_ID_MSIX    0x11

/* BAR flags kept in struct pci_device. */
#define PCI_BAR_IO        0x01
#define PCI_BAR_64        0x02
#define PCI_BAR_PREFETCH  0x04
#define PCI_BAR_UPPER     0x08  /* upper half of the previous 64-bit BAR */

/* Size decoded from the value read back after writing all ones to a BAR.
 * mask_hi is only used for 64-bit memory BARs. Returns 0 for an
 * unimplemented BAR. */
uint64_t pcicfg_bar_size(uint32_t mask_lo, uint32_t mask_hi, int is_io, int is_64);

/* Offset of the capability with this ID in a 256-byte configuration image,
 * or 0 when absent. Bounded walk: loops and bad pointers stop the search. */
int pcicfg_find_cap(const uint8_t *cfg, uint8_t id);

/* Offset (>= 0x100) of the PCIe extended capability with this ID in a
 * 4096-byte configuration image, or 0 when absent. Bounded walk. */
int pcicfg_find_ext_cap(const uint8_t *cfg, uint16_t id);

/* Number of PCIe extended capabilities in a 4096-byte image (bounded walk). */
int pcicfg_count_ext_caps(const uint8_t *cfg);

#endif
