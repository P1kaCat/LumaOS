/* SPDX-License-Identifier: GPL-3.0-only */
/* dma.h — DMA memory and device memory mapping (Phase 7f.1) */
#ifndef LUMAOS_DMA_H
#define LUMAOS_DMA_H

#include <stdint.h>
#include "../include/handoff.h"

/* Memory types for device mappings. */
#define MMIO_UC 0  /* uncached: device registers */
#define MMIO_WC 1  /* write-combining: framebuffers and apertures */

/* Program the PAT so that PWT=1, PCD=0 selects write-combining (entry 1).
 * Returns 0 on success, -1 when the CPU has no PAT (WC then falls back to UC). */
int pat_init(void);
int pat_wc_available(void);

/* Physically contiguous, zeroed pages for device DMA. The memory is identity
 * mapped in every address space, so the returned physical address is also the
 * kernel virtual address. align_pages must be >= 1. Returns 0 on failure. */
uint64_t dma_alloc_pages(uint64_t count, uint64_t align_pages);
void dma_free_pages(uint64_t phys, uint64_t count);

/* Map device memory into the kernel MMIO window (shared by every address
 * space, supervisor only) with the requested memory type. Returns the virtual
 * address of phys, or 0 on failure. The window is allocated linearly. */
void *mmio_map(uint64_t phys, uint64_t size, int type);
int mmio_unmap(void *va, uint64_t size);

/* Boot self-test; prints the [DMA7f1] marker on success. Returns 0 on success. */
int dma_selftest(struct lumaos_handoff *ho);

#endif
