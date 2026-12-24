/*
 * Ra OS — Physical Page Frame Allocator & Kernel Heap
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_MM_H
#define RA_MM_H

#include "ra/types.h"

#define RA_PAGE_SIZE 4096UL

typedef struct {
    uint64_t total_pages;
    uint64_t free_pages;
    uint64_t used_pages;
    uint64_t heap_total_bytes;
    uint64_t heap_used_bytes;
    uint64_t heap_free_bytes;
} mm_stats_t;

/* Initialize physical page allocator and initial kernel heap */
void mm_init(void);

/* 4 KiB physical page allocator */
void *pmm_alloc_page(void);
void *pmm_alloc_pages(size_t count);
void  pmm_free_page(void *page_addr);
void  pmm_free_pages(void *page_addr, size_t count);

/* General-purpose 16-byte aligned kernel heap */
void *kmalloc(size_t size);
void *kcalloc(size_t nmemb, size_t size);
void  kfree(void *ptr);

/* Collect current memory statistics */
void  mm_get_stats(mm_stats_t *out);

#endif /* RA_MM_H */
