/* NVIDIA discovery from an already-enumerated PCI snapshot.
 * No device enabling, BAR sizing, MMIO, DMA, IRQ or firmware access occurs.
 * These records describe assigned addresses only, never usable mapping extents.
 */
#ifndef LUMAOS_NVIDIA_H
#define LUMAOS_NVIDIA_H

#include <stdint.h>
#include "pci.h"

#define NVIDIA_PCI_VENDOR 0x10DEu

enum nvidia_result {
    NVIDIA_OK = 0,
    NVIDIA_NOT_TARGET = 1,
    NVIDIA_INVALID = -1,
    NVIDIA_UNSUPPORTED_BAR = -2,
    NVIDIA_BAR_CONTINUATION = -3
};

enum nvidia_bar_kind {
    NVIDIA_BAR_UNKNOWN = 0,
    NVIDIA_BAR_IO = 1,
    NVIDIA_BAR_MEMORY32 = 2,
    NVIDIA_BAR_MEMORY64 = 3
};

struct nvidia_bar {
    uint64_t base;
    uint64_t size;             /* Always zero: sizing has not been performed. */
    uint32_t raw_low;
    uint32_t raw_high;
    uint8_t slot;
    uint8_t slots;             /* One, or two for a 64-bit memory BAR. */
    uint8_t kind;
    uint8_t prefetchable;
    uint8_t assigned;          /* Base is nonzero; does not imply accessible. */
    uint8_t size_known;        /* Always false in this read-only phase. */
    uint16_t reserved;
};

struct nvidia_device_info {
    uint16_t vendor;
    uint16_t device_id;
    uint8_t bus;
    uint8_t device;
    uint8_t func;
    uint8_t subclass;
    uint8_t prog_if;
    uint8_t irq_line;
    uint8_t irq_pin;
    uint8_t bar_count;         /* Number of decoded BARs, excludes upper slots. */
    uint8_t assigned_bar_count;
    uint8_t known_device;      /* Label known, not a hardware support claim. */
    uint16_t reserved;
    struct nvidia_bar bars[6];
};

/* Input and output objects must be disjoint. Inputs are immutable.
 * Outputs are cleared before a reported error.
 * Normal PCI header and exactly six snapshot BAR dwords are required.
 * Selecting the high dword of a Mem64 BAR returns BAR_CONTINUATION.
 * Legacy 20-bit memory BARs and reserved encodings are unsupported.
 * A zero raw BAR cannot distinguish unimplemented from unassigned.
 */
int nvidia_decode_bar(const struct pci_device *snapshot, unsigned int slot,
                      struct nvidia_bar *out);
int nvidia_probe_device(const struct pci_device *snapshot,
                        struct nvidia_device_info *out);

/* Uses pci_device_count()/pci_device_at(); stores bounded value snapshots.
 * No PCI config read/write operations occur in this module.
 */
void nvidia_init(void);
int nvidia_inventory_count(void);
/* Borrowed immutable storage, valid until the next nvidia_init() call. */
const struct nvidia_device_info *nvidia_inventory_at(int index);

#endif
