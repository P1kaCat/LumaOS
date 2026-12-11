/* SPDX-License-Identifier: GPL-3.0-only */
/* mem.h — Paging + heap + page allocator + dynamic mapping */
#ifndef LUMAOS_MEM_H
#define LUMAOS_MEM_H

#include <stdint.h>
#include <stddef.h>
#include "../include/handoff.h"

void paging_init(void);
void heap_init(struct lumaos_handoff *ho);
void *kmalloc(uint64_t size);
void kfree(void *ptr);

/* Phase 3: per-process page tables */
#define MAX_PROCS 5 /* init + shell + compositor + two live clients */
uint64_t create_user_pml4(int idx, uint64_t user_phys_addr);

/* Phase 4: page allocator (4KB physical pages) */
#define PAGE_SIZE 4096ULL
void page_allocator_init(struct lumaos_handoff *ho);
uint64_t alloc_page(void);
void free_page(uint64_t phys);
uint64_t count_free_pages(void);
/* Phase 7f.1: physically contiguous pages (0 on failure) and kernel CR3. */
uint64_t alloc_pages_contig(uint64_t count, uint64_t align_pages);
void free_pages_contig(uint64_t phys, uint64_t count);
uint64_t kernel_cr3(void);

/* Phase 4: dynamic page mapping (4KB pages) */

/* Page table entry flags */
#define PTE_PRESENT  0x001
#define PTE_WRITABLE 0x002
#define PTE_USER     0x004
#define PTE_PWT      0x008  /* Phase 7f.1: PAT index bit 0 */
#define PTE_PCD      0x010  /* Phase 7f.1: PAT index bit 1 */
#define PTE_PS       0x080  /* Page Size bit (2MB in PD, 1GB in PDPT) */

/* map_page: create a 4KB mapping VA → PA in the page tables pointed by cr3.
   Returns 0 on success, -1 on error (can't allocate PT, or 2MB page exists),
   -2 if already mapped. */
int map_page(uint64_t cr3, uint64_t va, uint64_t pa, uint64_t flags);

/* unmap_page: remove a 4KB mapping. Returns 0 on success, -1 if not mapped. */
void reclaim_empty_pt(uint64_t cr3, uint64_t va);
int unmap_page(uint64_t cr3, uint64_t va);

/* get_page: read the PTE for va. Returns 0 if unmapped. */
uint64_t get_page(uint64_t cr3, uint64_t va);

/* free_user_pages: free all dynamically mapped 4KB pages (data + PT pages)
   in a VA range. Does not free 2MB large pages (kernel mappings).
   Called on process termination to clean up stack/heap. */
void free_user_pages(uint64_t cr3, uint64_t va_start, uint64_t va_end);

#endif
