/* SPDX-License-Identifier: GPL-3.0-only */
/* msi.h — message-signalled interrupts: vectors, MSI and MSI-X (Phase 7f.3) */
#ifndef LUMAOS_MSI_H
#define LUMAOS_MSI_H

#include <stdint.h>
#include "pci.h"

#define MSI_VECTOR_BASE  64
#define MSI_VECTOR_COUNT 32  /* vectors 64-95 */

/* Called in interrupt context with interrupts disabled; the LAPIC EOI is sent
 * after the handler returns. */
typedef void (*irq_vector_fn)(uint8_t vector, void *ctx);

/* Reserve a free vector in 64-95 for fn. Returns the vector, or -1. */
int irq_vector_alloc(irq_vector_fn fn, void *ctx);
void irq_vector_free(int vector);
/* Interrupts delivered on this vector since it was allocated. */
uint64_t irq_vector_count(int vector);

/* Interrupt entry for vectors 64-95 (called from irq_handler). */
void msi_dispatch(uint8_t vector);

/* MSI: program the capability for one message on vector and enable it
 * (INTx is disabled while MSI or MSI-X is on). Returns 0 on success. */
int pci_msi_enable(struct pci_device *dev, int vector);
void pci_msi_disable(struct pci_device *dev);

/* MSI-X: program table entry to deliver vector, unmask it and enable MSI-X.
 * The table is mapped uncached once per device. Returns 0 on success. */
int pci_msix_enable_entry(struct pci_device *dev, int entry, int vector);
void pci_msix_mask_entry(struct pci_device *dev, int entry, int masked);
void pci_msix_disable(struct pci_device *dev);
/* Number of MSI-X table entries, 0 without MSI-X. */
int pci_msix_table_size(struct pci_device *dev);

/* Boot self-test of MSI programming on an MSI-capable device (no delivery). */
int msi_readback_selftest(void);

#endif
