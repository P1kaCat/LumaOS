/* SPDX-License-Identifier: GPL-3.0-only */
/* pagerun.c — search for a run of free pages in an allocation bitmap (Phase 7f.1) */
#include "pagerun.h"

static int used(const uint8_t *bitmap, uint64_t idx) {
    return (bitmap[idx / 8] >> (idx % 8)) & 1;
}

int64_t pagerun_find(const uint8_t *bitmap, uint64_t nbits, uint64_t first,
                     uint64_t count, uint64_t align) {
    if (!bitmap || !count || !align || count > nbits) return -1;
    uint64_t i = (first + align - 1) / align * align;
    while (i < nbits && count <= nbits - i) {
        uint64_t j = 0;
        while (j < count && !used(bitmap, i + j)) j++;
        if (j == count) return (int64_t)i;
        /* Restart after the page in use, at the next aligned index. */
        uint64_t next = i + j + 1;
        i = (next + align - 1) / align * align;
    }
    return -1;
}
