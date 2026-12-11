/* SPDX-License-Identifier: GPL-3.0-only */
/* pagerun.h — search for a run of free pages in an allocation bitmap (Phase 7f.1) */
#ifndef LUMAOS_PAGERUN_H
#define LUMAOS_PAGERUN_H

#include <stdint.h>

/* Bit i set = page i in use. Returns the lowest index i >= first, multiple of
 * align, such that bits [i, i + count) are all clear; -1 when none exists.
 * Pure function: no side effects, usable from host tests. */
int64_t pagerun_find(const uint8_t *bitmap, uint64_t nbits, uint64_t first,
                     uint64_t count, uint64_t align);

#endif
