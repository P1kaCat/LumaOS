/* SPDX-License-Identifier: GPL-3.0-only */
/* virtio_gpu.c — virtio-gpu 2D driver over modern virtio-pci (Phase 10, Virtual GPU)
 *
 * Uses the Phase 7f services: PCI capabilities and BARs (7f.2), uncached
 * device mappings and DMA pages (7f.1), an MSI-X vector for the control queue
 * (7f.3) and TSC timeouts (7f.4).
 *
 * Transport: virtio 1.x PCI vendor capabilities (common, notify, ISR, device
 * configuration), split virtqueues. Commands are submitted synchronously:
 * request descriptor (device readable) + response descriptor (device
 * writable), then the used ring is polled with a timeout. The MSI-X interrupt
 * raised for each used buffer is counted.
 */
#include "virtio_gpu.h"
#include "pci.h"
#include "pcicfg.h"
#include "dma.h"
#include "mem.h"
#include "msi.h"
#include "ksync.h"
#include "cpu.h"

/* ===== virtio-pci ===== */

#define VIRTIO_VENDOR      0x1AF4
#define VIRTIO_GPU_DEVICE  0x1050
#define PCI_CAP_VENDOR     0x09

#define VIRTIO_CAP_COMMON  1
#define VIRTIO_CAP_NOTIFY  2
#define VIRTIO_CAP_ISR     3
#define VIRTIO_CAP_DEVICE  4

#define STATUS_ACK         1
#define STATUS_DRIVER      2
#define STATUS_DRIVER_OK   4
#define STATUS_FEATURES_OK 8
#define STATUS_FAILED      128

#define NO_VECTOR 0xFFFF

/* Common configuration structure offsets (virtio 1.x, 4.1.4.3). */
#define C_DFSELECT   0x00
#define C_DF         0x04
#define C_GFSELECT   0x08
#define C_GF         0x0C
#define C_MSIX       0x10
#define C_NUMQ       0x12
#define C_STATUS     0x14
#define C_Q_SELECT   0x16
#define C_Q_SIZE     0x18
#define C_Q_MSIX     0x1A
#define C_Q_ENABLE   0x1C
#define C_Q_NOFF     0x1E
#define C_Q_DESC     0x20
#define C_Q_DRIVER   0x28
#define C_Q_DEVICE   0x30

#define QUEUE_MAX 64
#define DESC_F_NEXT  1
#define DESC_F_WRITE 2

struct vq_desc { uint64_t addr; uint32_t len; uint16_t flags; uint16_t next; } __attribute__((packed));

static volatile uint8_t *common, *notify_base, *devcfg;
static uint32_t notify_mult;
static uint16_t q_size, q_notify_off;
static volatile struct vq_desc *q_desc;
static volatile uint16_t *q_avail;  /* flags, idx, ring[N] */
static volatile uint8_t *q_used;    /* flags, idx, ring[N] of {id, len} */
static uint16_t avail_idx, used_seen;
static uint64_t cmd_page;           /* request at offset 0, response at 2048 */
static int msix_vector = -1;

static uint8_t  r8(volatile uint8_t *b, int o)  { return *(volatile uint8_t *)(b + o); }
static uint16_t r16(volatile uint8_t *b, int o) { return *(volatile uint16_t *)(b + o); }
static uint32_t r32(volatile uint8_t *b, int o) { return *(volatile uint32_t *)(b + o); }
static void w8(volatile uint8_t *b, int o, uint8_t v)   { *(volatile uint8_t *)(b + o) = v; }
static void w16(volatile uint8_t *b, int o, uint16_t v) { *(volatile uint16_t *)(b + o) = v; }
static void w32(volatile uint8_t *b, int o, uint32_t v) { *(volatile uint32_t *)(b + o) = v; }
static void w64(volatile uint8_t *b, int o, uint64_t v) { w32(b, o, (uint32_t)v); w32(b, o + 4, (uint32_t)(v >> 32)); }

static volatile uint8_t *map_cap(struct pci_device *d, uint8_t cap, uint32_t *length) {
    uint8_t bar = pci_config_read8(d->bus, d->device, d->func, (uint8_t)(cap + 4));
    uint32_t off = pci_config_read32(d->bus, d->device, d->func, (uint8_t)(cap + 8));
    uint32_t len = pci_config_read32(d->bus, d->device, d->func, (uint8_t)(cap + 12));
    if (bar > 5 || !d->bar_size[bar] || (d->bar_flags[bar] & PCI_BAR_IO) || !len) return 0;
    if ((uint64_t)off + len > d->bar_size[bar]) return 0;
    if (length) *length = len;
    return (volatile uint8_t *)mmio_map(d->bar_base[bar] + off, len, MMIO_UC);
}

static int find_caps(struct pci_device *d) {
    common = notify_base = devcfg = 0;
    if (!(pci_config_read16(d->bus, d->device, d->func, 0x06) & 0x10)) return -1;
    uint8_t ptr = pci_config_read8(d->bus, d->device, d->func, 0x34) & 0xFC;
    for (int n = 0; n < 48 && ptr >= 0x40; n++) {
        uint8_t id = pci_config_read8(d->bus, d->device, d->func, ptr);
        if (id == PCI_CAP_VENDOR) {
            uint8_t type = pci_config_read8(d->bus, d->device, d->func, (uint8_t)(ptr + 3));
            if (type == VIRTIO_CAP_COMMON && !common) common = map_cap(d, ptr, 0);
            else if (type == VIRTIO_CAP_DEVICE && !devcfg) devcfg = map_cap(d, ptr, 0);
            else if (type == VIRTIO_CAP_NOTIFY && !notify_base) {
                notify_base = map_cap(d, ptr, 0);
                notify_mult = pci_config_read32(d->bus, d->device, d->func, (uint8_t)(ptr + 16));
            }
        }
        ptr = pci_config_read8(d->bus, d->device, d->func, (uint8_t)(ptr + 1)) & 0xFC;
    }
    return common && notify_base && devcfg ? 0 : -1;
}

/* ===== Control queue ===== */

static volatile uint32_t irq_hits;
static void vq_irq(uint8_t vector, void *ctx) { (void)vector; (void)ctx; irq_hits++; }

static int setup_queue(uint16_t index, int vector_entry) {
    w16(common, C_Q_SELECT, index);
    uint16_t size = r16(common, C_Q_SIZE);
    if (!size) return -1;
    if (size > QUEUE_MAX) size = QUEUE_MAX;
    w16(common, C_Q_SIZE, size);
    uint64_t desc = dma_alloc_pages(1, 1), avail = dma_alloc_pages(1, 1), used = dma_alloc_pages(1, 1);
    if (!desc || !avail || !used) return -1;
    w64(common, C_Q_DESC, desc);
    w64(common, C_Q_DRIVER, avail);
    w64(common, C_Q_DEVICE, used);
    if (vector_entry >= 0) {
        w16(common, C_Q_MSIX, (uint16_t)vector_entry);
        if (r16(common, C_Q_MSIX) != vector_entry) return -1;  /* device refused the vector */
    }
    q_notify_off = r16(common, C_Q_NOFF);
    w16(common, C_Q_ENABLE, 1);
    q_size = size;
    q_desc = (volatile struct vq_desc *)(unsigned long)desc;
    q_avail = (volatile uint16_t *)(unsigned long)avail;
    q_used = (volatile uint8_t *)(unsigned long)used;
    avail_idx = used_seen = 0;
    return 0;
}

/* Submit request (req_len bytes at cmd_page) and wait for the response
 * (resp_len bytes at cmd_page + 2048). Returns the response type or 0. */
static uint32_t submit(uint32_t req_len, uint32_t resp_len) {
    uint64_t req = cmd_page, resp = cmd_page + 2048;
    volatile uint32_t *r = (volatile uint32_t *)(unsigned long)resp;
    r[0] = 0;
    q_desc[0].addr = req;  q_desc[0].len = req_len;  q_desc[0].flags = DESC_F_NEXT;  q_desc[0].next = 1;
    q_desc[1].addr = resp; q_desc[1].len = resp_len; q_desc[1].flags = DESC_F_WRITE; q_desc[1].next = 0;
    q_avail[2 + (avail_idx % q_size)] = 0;  /* head descriptor */
    __asm__ volatile ("" ::: "memory");
    avail_idx++;
    q_avail[1] = avail_idx;
    __asm__ volatile ("mfence" ::: "memory");
    w16(notify_base, (int)(q_notify_off * notify_mult), 0);  /* queue 0 */

    uint64_t deadline = time_ns() + 2000000000ULL;
    while (*(volatile uint16_t *)(q_used + 2) == used_seen) {
        if (time_ns() > deadline) return 0;
        __asm__ volatile ("pause");
    }
    used_seen++;
    __asm__ volatile ("" ::: "memory");
    return r[0];
}

/* ===== virtio-gpu commands ===== */

#define CMD_GET_DISPLAY_INFO     0x0100
#define CMD_RESOURCE_CREATE_2D   0x0101
#define CMD_SET_SCANOUT          0x0103
#define CMD_RESOURCE_FLUSH       0x0104
#define CMD_TRANSFER_TO_HOST_2D  0x0105
#define CMD_ATTACH_BACKING       0x0106
#define RESP_OK_NODATA           0x1100
#define RESP_OK_DISPLAY_INFO     0x1101
#define FORMAT_B8G8R8X8_UNORM    2

static uint32_t *req_words(void) {
    uint32_t *w = (uint32_t *)(unsigned long)cmd_page;
    for (int i = 0; i < 512; i++) w[i] = 0;  /* request half only */
    return w;
}

uint32_t virtio_gpu_pattern(uint32_t x, uint32_t width) {
    static const uint32_t bars[4] = { 0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0x00FFFFFFu };
    uint32_t i = width ? (x * 4u) / width : 0;
    return bars[i > 3 ? 3 : i];
}

static char *utoa(uint64_t n, char *buf) {
    char tmp[24]; int i = 0;
    if (!n) tmp[i++] = '0';
    while (n) { tmp[i++] = (char)('0' + n % 10); n /= 10; }
    int j = 0; while (i) buf[j++] = tmp[--i]; buf[j] = 0;
    return buf;
}

static int fail(const char *why) {
    serial_puts("[!] VGPU10 FAILED: ");
    serial_puts(why);
    serial_puts("\n");
    if (common) w8(common, C_STATUS, r8(common, C_STATUS) | STATUS_FAILED);
    return -1;
}

int virtio_gpu_init(void) {
    char buf[24];
    struct pci_device *dev = pci_find_device(VIRTIO_VENDOR, VIRTIO_GPU_DEVICE);
    if (!dev) {
        serial_puts("[VGPU10] no virtio-gpu device (skipped)\n");
        return 1;
    }
    pci_enable_device(dev);
    if (find_caps(dev) != 0) return fail("virtio-pci capabilities");

    /* Reset, then ACKNOWLEDGE and DRIVER. */
    w8(common, C_STATUS, 0);
    for (int i = 0; i < 1000000 && r8(common, C_STATUS); i++) __asm__ volatile ("pause");
    w8(common, C_STATUS, STATUS_ACK);
    w8(common, C_STATUS, STATUS_ACK | STATUS_DRIVER);

    /* Features: only VIRTIO_F_VERSION_1 (bit 32); no 3D, no EDID. */
    w32(common, C_DFSELECT, 1);
    if (!(r32(common, C_DF) & 1)) return fail("device lacks VIRTIO_F_VERSION_1");
    w32(common, C_GFSELECT, 0); w32(common, C_GF, 0);
    w32(common, C_GFSELECT, 1); w32(common, C_GF, 1);
    w8(common, C_STATUS, STATUS_ACK | STATUS_DRIVER | STATUS_FEATURES_OK);
    if (!(r8(common, C_STATUS) & STATUS_FEATURES_OK)) return fail("features not accepted");

    /* MSI-X entry 0 for the control queue, before the queue is configured. */
    int vector_entry = -1;
    if (dev->cap_msix) {
        msix_vector = irq_vector_alloc(vq_irq, 0);
        if (msix_vector >= 0 && pci_msix_enable_entry(dev, 0, msix_vector) == 0) vector_entry = 0;
    }
    w16(common, C_MSIX, NO_VECTOR);
    if (setup_queue(0, vector_entry) != 0) return fail("control queue");
    cmd_page = dma_alloc_pages(1, 1);
    if (!cmd_page) return fail("command page");
    w8(common, C_STATUS, STATUS_ACK | STATUS_DRIVER | STATUS_FEATURES_OK | STATUS_DRIVER_OK);

    uint32_t num_scanouts = r32(devcfg, 8);

    /* GET_DISPLAY_INFO: hdr (24) + 16 x {rect(16), enabled(4), flags(4)}. */
    uint32_t *w = req_words();
    w[0] = CMD_GET_DISPLAY_INFO;
    if (submit(24, 24 + 16 * 24) != RESP_OK_DISPLAY_INFO) return fail("GET_DISPLAY_INFO");
    volatile uint32_t *info = (volatile uint32_t *)(unsigned long)(cmd_page + 2048 + 24);
    uint32_t width = info[2], height = info[3], enabled = info[4];
    if (!enabled || !width || !height) return fail("scanout 0 not enabled");
    if (width > 1024) width = 1024;
    if (height > 768) height = 768;

    /* Guest backing: contiguous DMA pages holding the B8G8R8X8 image. */
    uint64_t bytes = (uint64_t)width * height * 4;
    uint64_t pages = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t fb = dma_alloc_pages(pages, 1);
    if (!fb) return fail("backing memory");
    uint32_t *px = (uint32_t *)(unsigned long)fb;
    for (uint32_t y = 0; y < height; y++)
        for (uint32_t x = 0; x < width; x++)
            px[y * width + x] = virtio_gpu_pattern(x, width);

    const uint32_t rid = 1;
    w = req_words();  /* RESOURCE_CREATE_2D: hdr, resource_id, format, width, height */
    w[0] = CMD_RESOURCE_CREATE_2D; w[6] = rid; w[7] = FORMAT_B8G8R8X8_UNORM; w[8] = width; w[9] = height;
    if (submit(40, 24) != RESP_OK_NODATA) return fail("RESOURCE_CREATE_2D");

    w = req_words();  /* ATTACH_BACKING: hdr, resource_id, nr_entries, {addr(8), length, padding} */
    w[0] = CMD_ATTACH_BACKING; w[6] = rid; w[7] = 1;
    w[8] = (uint32_t)fb; w[9] = (uint32_t)(fb >> 32); w[10] = (uint32_t)bytes;
    if (submit(48, 24) != RESP_OK_NODATA) return fail("RESOURCE_ATTACH_BACKING");

    w = req_words();  /* TRANSFER_TO_HOST_2D: hdr, rect, offset(8), resource_id, padding */
    w[0] = CMD_TRANSFER_TO_HOST_2D; w[8] = width; w[9] = height; w[12] = rid;
    if (submit(56, 24) != RESP_OK_NODATA) return fail("TRANSFER_TO_HOST_2D");

    w = req_words();  /* SET_SCANOUT: hdr, rect, scanout_id, resource_id */
    w[0] = CMD_SET_SCANOUT; w[8] = width; w[9] = height; w[10] = 0; w[11] = rid;
    if (submit(48, 24) != RESP_OK_NODATA) return fail("SET_SCANOUT");

    w = req_words();  /* RESOURCE_FLUSH: hdr, rect, resource_id, padding */
    w[0] = CMD_RESOURCE_FLUSH; w[8] = width; w[9] = height; w[10] = rid;
    if (submit(48, 24) != RESP_OK_NODATA) return fail("RESOURCE_FLUSH");

    /* Interrupts for the used buffers arrive on the MSI-X vector. */
    for (int t = 0; t < 50 && vector_entry >= 0 && !irq_hits; t++) __asm__ volatile ("hlt" ::: "memory");

    serial_puts("[VGPU10] virtio-gpu scanout 0 shows the test pattern: ");
    serial_puts(utoa(width, buf)); serial_puts("x"); serial_puts(utoa(height, buf));
    serial_puts(" B8G8R8X8, scanouts="); serial_puts(utoa(num_scanouts, buf));
    serial_puts(", 6 commands, msix-irqs="); serial_puts(utoa(irq_hits, buf));
    serial_puts("\n");
    return 0;
}
