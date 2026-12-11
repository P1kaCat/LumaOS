/* SPDX-License-Identifier: GPL-3.0-only */
/* firmware.c — load firmware files from disk into physical pages (Phase 7f.5) */
#include "firmware.h"
#include "vfs.h"
#include "mem.h"
#include "cpu.h"

#define ENTRIES_PER_INDEX 512

static void zero_page(uint64_t phys) {
    uint64_t *p = (uint64_t *)(unsigned long)phys;
    for (int i = 0; i < 512; i++) p[i] = 0;
}

uint64_t firmware_page(const struct firmware *fw, uint64_t i) {
    if (!fw || i >= fw->npages) return 0;
    uint64_t *idx = (uint64_t *)(unsigned long)fw->index[i / ENTRIES_PER_INDEX];
    return idx ? idx[i % ENTRIES_PER_INDEX] : 0;
}

void firmware_release(struct firmware *fw) {
    if (!fw) return;
    for (int k = 0; k < FIRMWARE_INDEX_PAGES; k++) {
        uint64_t *idx = (uint64_t *)(unsigned long)fw->index[k];
        if (!idx) continue;
        for (int e = 0; e < ENTRIES_PER_INDEX; e++)
            if (idx[e]) free_page(idx[e]);
        free_page(fw->index[k]);
        fw->index[k] = 0;
    }
    fw->size = 0;
    fw->npages = 0;
}

int firmware_load(const char *name, struct firmware *fw) {
    if (!name || !fw) return -1;
    for (int k = 0; k < FIRMWARE_INDEX_PAGES; k++) fw->index[k] = 0;
    fw->size = 0;
    fw->npages = 0;

    int fd = vfs_open(name);
    if (fd < 0) return -1;
    int64_t size = vfs_size(fd);
    uint64_t npages = size > 0 ? ((uint64_t)size + PAGE_SIZE - 1) / PAGE_SIZE : 0;
    if (size <= 0 || npages > (uint64_t)FIRMWARE_INDEX_PAGES * ENTRIES_PER_INDEX) {
        vfs_close(fd);
        return -1;
    }

    uint64_t remaining = (uint64_t)size;
    for (uint64_t i = 0; i < npages; i++) {
        uint64_t k = i / ENTRIES_PER_INDEX;
        if (!fw->index[k]) {
            fw->index[k] = alloc_page();
            if (!fw->index[k]) goto fail;
            zero_page(fw->index[k]);
        }
        uint64_t page = alloc_page();
        if (!page) goto fail;
        ((uint64_t *)(unsigned long)fw->index[k])[i % ENTRIES_PER_INDEX] = page;
        fw->npages = i + 1;
        zero_page(page);
        uint32_t chunk = (uint32_t)(remaining < PAGE_SIZE ? remaining : PAGE_SIZE);
        if (vfs_read(fd, (void *)(unsigned long)page, chunk) != (int)chunk) goto fail;
        remaining -= chunk;
    }
    vfs_close(fd);
    fw->size = (uint64_t)size;
    return 0;

fail:
    vfs_close(fd);
    fw->npages = npages;  /* release every page recorded in the index */
    firmware_release(fw);
    return -1;
}

uint64_t firmware_read(const struct firmware *fw, uint64_t off, void *buf, uint64_t len) {
    if (!fw || off >= fw->size) return 0;
    if (len > fw->size - off) len = fw->size - off;
    uint8_t *out = (uint8_t *)buf;
    for (uint64_t done = 0; done < len; ) {
        uint64_t pos = off + done;
        const uint8_t *page = (const uint8_t *)(unsigned long)firmware_page(fw, pos / PAGE_SIZE);
        uint64_t in_page = pos % PAGE_SIZE;
        uint64_t n = PAGE_SIZE - in_page;
        if (n > len - done) n = len - done;
        for (uint64_t i = 0; i < n; i++) out[done + i] = page[in_page + i];
        done += n;
    }
    return len;
}

/* ===== Self-test ===== */

/* Same formula as the FWTEST.BIN generator in the Makefile. */
static uint8_t pattern(uint64_t i) {
    return (uint8_t)((i * 131u + (i >> 8) * 7u + 0x5Au) & 0xFFu);
}

#define FWTEST_SIZE 196613u  /* not a multiple of the page or cluster size */

static char *utoa(uint64_t n, char *buf) {
    char tmp[24]; int i = 0;
    if (!n) tmp[i++] = '0';
    while (n) { tmp[i++] = (char)('0' + n % 10); n /= 10; }
    int j = 0; while (i) buf[j++] = tmp[--i]; buf[j] = 0;
    return buf;
}

static int fail(const char *why) {
    serial_puts("[!] FW7f5 self-test FAILED: ");
    serial_puts(why);
    serial_puts("\n");
    return -1;
}

int firmware_selftest(void) {
    char buf[24];
    static struct firmware fw;
    uint64_t before = count_free_pages();
    if (firmware_load("nofile.bin", &fw) == 0) return fail("missing file reported as loaded");
    if (count_free_pages() != before) return fail("pages leaked by a failed load");
    if (firmware_load("fwtest.bin", &fw) != 0) return fail("load FWTEST.BIN");
    if (fw.size != FWTEST_SIZE) return fail("size");
    if (fw.npages != (FWTEST_SIZE + PAGE_SIZE - 1) / PAGE_SIZE) return fail("page count");
    for (uint64_t i = 0; i < fw.size; i++) {
        const uint8_t *page = (const uint8_t *)(unsigned long)firmware_page(&fw, i / PAGE_SIZE);
        if (!page || page[i % PAGE_SIZE] != pattern(i)) return fail("content");
    }
    const uint8_t *last = (const uint8_t *)(unsigned long)firmware_page(&fw, fw.npages - 1);
    for (uint64_t i = fw.size % PAGE_SIZE; i < PAGE_SIZE; i++) if (last[i]) return fail("tail not zeroed");
    uint8_t span[64];
    uint64_t off = 3 * PAGE_SIZE - 17;  /* crosses a page boundary */
    if (firmware_read(&fw, off, span, sizeof span) != sizeof span) return fail("read length");
    for (uint64_t i = 0; i < sizeof span; i++) if (span[i] != pattern(off + i)) return fail("read across pages");
    if (firmware_read(&fw, fw.size - 5, span, 64) != 5) return fail("read clipped at end");
    uint64_t pages = fw.npages;
    firmware_release(&fw);
    if (count_free_pages() != before) return fail("pages not returned");

    serial_puts("[FW7f5] firmware load test passed: FWTEST.BIN ");
    serial_puts(utoa(FWTEST_SIZE, buf));
    serial_puts(" bytes in ");
    serial_puts(utoa(pages, buf));
    serial_puts(" pages, content verified, pages returned\n");
    return 0;
}
