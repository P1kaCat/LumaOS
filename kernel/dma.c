/* SPDX-License-Identifier: GPL-3.0-only */
/* dma.c — DMA memory and device memory mapping (Phase 7f.1)
 *
 * - dma_alloc_pages: physically contiguous, aligned, zeroed pages from the page
 *   allocator. They lie in identity-mapped RAM, so phys == kernel VA.
 * - pat_init: PAT entry 1 becomes write-combining (PWT=1, PCD=0); entry 3
 *   (PWT=1, PCD=1) stays uncached.
 * - mmio_map: 4 KiB mappings in the kernel MMIO window (VA 4 GiB - 5 GiB),
 *   shared by every address space through mem.c's mmio_pd.
 */
#include "dma.h"
#include "mem.h"

#define COM1 0x3F8
static void serial_putc(char c) { __asm__ volatile ("outb %0, %1" : : "a"(c), "dN"((uint16_t)COM1)); }
static void serial_puts(const char *s) { while (*s) { if (*s == '\n') serial_putc('\r'); serial_putc(*s++); } }

#define MSR_PAT 0x277
#define PAT_TYPE_WC 0x01ULL
#define MMIO_WINDOW_BASE 0x100000000ULL
#define MMIO_WINDOW_SIZE 0x40000000ULL

static int pat_ready;
static uint64_t mmio_next = MMIO_WINDOW_BASE;

static uint64_t rdmsr(uint32_t msr) {
    uint32_t lo, hi;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}

static void wrmsr(uint32_t msr, uint64_t value) {
    __asm__ volatile ("wrmsr" : : "c"(msr), "a"((uint32_t)value), "d"((uint32_t)(value >> 32)) : "memory");
}

int pat_init(void) {
    uint32_t a, b, c, d;
    __asm__ volatile ("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
    if (!(d & (1u << 16))) {
        serial_puts("[!] PAT not supported: write-combining mappings fall back to uncached\n");
        return -1;
    }
    uint64_t pat = rdmsr(MSR_PAT);
    pat = (pat & ~(0xFFULL << 8)) | (PAT_TYPE_WC << 8);  /* PA1 = WC */
    __asm__ volatile ("wbinvd" ::: "memory");
    wrmsr(MSR_PAT, pat);
    __asm__ volatile ("wbinvd" ::: "memory");
    uint64_t cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    __asm__ volatile ("mov %0, %%cr3" : : "r"(cr3) : "memory");
    pat_ready = 1;
    serial_puts("[+] PAT: entry 1 = write-combining\n");
    return 0;
}

int pat_wc_available(void) { return pat_ready; }

uint64_t dma_alloc_pages(uint64_t count, uint64_t align_pages) {
    if (!count || !align_pages) return 0;
    uint64_t phys = alloc_pages_contig(count, align_pages);
    if (!phys) return 0;
    uint8_t *p = (uint8_t *)(unsigned long)phys;
    for (uint64_t i = 0; i < count * PAGE_SIZE; i++) p[i] = 0;
    return phys;
}

void dma_free_pages(uint64_t phys, uint64_t count) {
    if (phys && count) free_pages_contig(phys, count);
}

void *mmio_map(uint64_t phys, uint64_t size, int type) {
    if (!size) return 0;
    uint64_t offset = phys & 0xFFF;
    uint64_t start = phys & ~0xFFFULL;
    uint64_t pages = (offset + size + 0xFFF) / PAGE_SIZE;
    if (pages > (MMIO_WINDOW_BASE + MMIO_WINDOW_SIZE - mmio_next) / PAGE_SIZE) return 0;
    uint64_t flags = PTE_PRESENT | PTE_WRITABLE |
                     ((type == MMIO_WC && pat_ready) ? PTE_PWT : (PTE_PWT | PTE_PCD));
    uint64_t va = mmio_next;
    for (uint64_t i = 0; i < pages; i++) {
        if (map_page(kernel_cr3(), va + i * PAGE_SIZE, start + i * PAGE_SIZE, flags) != 0) {
            for (uint64_t k = 0; k < i; k++) unmap_page(kernel_cr3(), va + k * PAGE_SIZE);
            return 0;
        }
    }
    mmio_next += pages * PAGE_SIZE;
    return (void *)(unsigned long)(va + offset);
}

int mmio_unmap(void *va, uint64_t size) {
    uint64_t addr = (uint64_t)(unsigned long)va;
    if (!size || addr < MMIO_WINDOW_BASE || addr >= MMIO_WINDOW_BASE + MMIO_WINDOW_SIZE) return -1;
    uint64_t start = addr & ~0xFFFULL;
    uint64_t pages = ((addr & 0xFFF) + size + 0xFFF) / PAGE_SIZE;
    int ret = 0;
    for (uint64_t i = 0; i < pages; i++)
        if (unmap_page(kernel_cr3(), start + i * PAGE_SIZE) != 0) ret = -1;
    return ret;
}

static int fail(const char *why) {
    serial_puts("[!] DMA7f1 self-test FAILED: ");
    serial_puts(why);
    serial_puts("\n");
    return -1;
}

int dma_selftest(struct lumaos_handoff *ho) {
    uint64_t before = count_free_pages();

    uint64_t a = dma_alloc_pages(16, 16);
    if (!a) return fail("16-page allocation");
    if (a & 0xFFFF) return fail("64 KiB alignment");
    if (count_free_pages() != before - 16) return fail("free page count after allocation");
    uint8_t *pa = (uint8_t *)(unsigned long)a;
    for (uint64_t i = 0; i < 16 * PAGE_SIZE; i++) if (pa[i]) return fail("zeroed memory");
    for (uint64_t i = 0; i < 16 * PAGE_SIZE; i++) pa[i] = (uint8_t)(i * 7);

    uint64_t b = dma_alloc_pages(3, 1);
    if (!b) return fail("3-page allocation");
    if (b < a + 16 * PAGE_SIZE && a < b + 3 * PAGE_SIZE) return fail("overlapping allocations");
    for (uint64_t i = 0; i < 16 * PAGE_SIZE; i++) if (pa[i] != (uint8_t)(i * 7)) return fail("pattern kept");

    dma_free_pages(b, 3);
    dma_free_pages(a, 16);
    if (count_free_pages() != before) return fail("free page count after release");

    if (pat_ready && ((rdmsr(MSR_PAT) >> 8) & 0xFF) != PAT_TYPE_WC) return fail("PAT entry 1");

    if (ho && ho->framebuffer) {
        volatile uint32_t *ident = (volatile uint32_t *)(unsigned long)ho->framebuffer;
        volatile uint32_t *wc = (volatile uint32_t *)mmio_map(ho->framebuffer, PAGE_SIZE, MMIO_WC);
        volatile uint32_t *uc = (volatile uint32_t *)mmio_map(ho->framebuffer, PAGE_SIZE, MMIO_UC);
        if (!wc || !uc) return fail("framebuffer mapping");
        uint64_t wc_pte = get_page(kernel_cr3(), (uint64_t)(unsigned long)wc);
        uint64_t uc_pte = get_page(kernel_cr3(), (uint64_t)(unsigned long)uc);
        uint64_t want_wc = pat_ready ? PTE_PWT : (PTE_PWT | PTE_PCD);
        if ((wc_pte & (PTE_PWT | PTE_PCD)) != want_wc) return fail("write-combining PTE bits");
        if ((uc_pte & (PTE_PWT | PTE_PCD)) != (PTE_PWT | PTE_PCD)) return fail("uncached PTE bits");
        uint32_t saved = uc[0];
        wc[0] = 0x00123456u;
        __asm__ volatile ("sfence" ::: "memory");
        int same = uc[0] == 0x00123456u && ident[0] == 0x00123456u;
        uc[0] = saved;
        if (mmio_unmap((void *)wc, PAGE_SIZE) || mmio_unmap((void *)uc, PAGE_SIZE)) return fail("unmap");
        if (!same) return fail("write-combining write not visible through uncached mapping");
    }

    serial_puts("[DMA7f1] contiguous DMA + PAT WC/UC mapping test passed\n");
    return 0;
}
