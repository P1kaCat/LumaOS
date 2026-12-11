/* SPDX-License-Identifier: GPL-3.0-only */
/* pcicfg.c — pure helpers over PCI configuration space images (Phase 7f.2) */
#include "pcicfg.h"

static uint32_t rd32(const uint8_t *cfg, int off) {
    return (uint32_t)cfg[off] | ((uint32_t)cfg[off + 1] << 8) |
           ((uint32_t)cfg[off + 2] << 16) | ((uint32_t)cfg[off + 3] << 24);
}

uint64_t pcicfg_bar_size(uint32_t mask_lo, uint32_t mask_hi, int is_io, int is_64) {
    if (is_io) {
        uint32_t m = mask_lo & ~0x3u;
        if (!m) return 0;
        m |= 0xFFFF0000u;  /* I/O BARs may implement only 16 address bits */
        return (uint64_t)(~m) + 1;
    }
    uint64_t m = mask_lo & ~0xFull;
    if (is_64) {
        m |= (uint64_t)mask_hi << 32;
        if (!m) return 0;
    } else {
        if (!m) return 0;
        m |= 0xFFFFFFFF00000000ull;
    }
    return ~m + 1;
}

int pcicfg_find_cap(const uint8_t *cfg, uint8_t id) {
    if (!cfg || !(cfg[0x06] & 0x10)) return 0;  /* status: capability list */
    int ptr = cfg[0x34] & 0xFC;
    for (int n = 0; n < 48 && ptr >= 0x40 && ptr <= 0xFC; n++) {
        if (cfg[ptr] == id) return ptr;
        ptr = cfg[ptr + 1] & 0xFC;
    }
    return 0;
}

int pcicfg_find_ext_cap(const uint8_t *cfg, uint16_t id) {
    if (!cfg) return 0;
    int off = 0x100;
    for (int n = 0; n < 960 && off >= 0x100 && off <= 0xFFC; n++) {
        uint32_t hdr = rd32(cfg, off);
        if (hdr == 0 || hdr == 0xFFFFFFFFu) return 0;
        if ((hdr & 0xFFFF) == id) return off;
        off = (int)((hdr >> 20) & 0xFFC);
    }
    return 0;
}

int pcicfg_count_ext_caps(const uint8_t *cfg) {
    if (!cfg) return 0;
    int off = 0x100, count = 0;
    for (int n = 0; n < 960 && off >= 0x100 && off <= 0xFFC; n++) {
        uint32_t hdr = rd32(cfg, off);
        if (hdr == 0 || hdr == 0xFFFFFFFFu) break;
        count++;
        off = (int)((hdr >> 20) & 0xFFC);
    }
    return count;
}
