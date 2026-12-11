/* SPDX-License-Identifier: GPL-3.0-only */
/* firmware.h — load firmware files from disk into physical pages (Phase 7f.5) */
#ifndef LUMAOS_FIRMWARE_H
#define LUMAOS_FIRMWARE_H

#include <stdint.h>

/* Index pages hold 512 physical page addresses each: 64 index pages cover
 * 32768 pages (128 MiB), the whole page allocator. */
#define FIRMWARE_INDEX_PAGES 64

struct firmware {
    uint64_t size;    /* file size in bytes */
    uint64_t npages;  /* data pages (the tail of the last page is zeroed) */
    uint64_t index[FIRMWARE_INDEX_PAGES];
};

/* Load a file from the root directory (8.3 name). Data pages need not be
 * contiguous; drivers copy or map them as their hardware requires.
 * Returns 0 on success; on failure nothing stays allocated. */
int firmware_load(const char *name, struct firmware *fw);
void firmware_release(struct firmware *fw);
/* Physical address of data page i (identity mapped), 0 when out of range. */
uint64_t firmware_page(const struct firmware *fw, uint64_t i);
/* Copy len bytes from offset off; returns the bytes copied. */
uint64_t firmware_read(const struct firmware *fw, uint64_t off, void *buf, uint64_t len);

/* Boot self-test on FWTEST.BIN; prints the [FW7f5] marker. */
int firmware_selftest(void);

#endif
