/*
 * Ra OS — Physical Page Frame Allocator (Bitmap) & Kernel Heap
 * Target: Raspberry Pi 3 Model B+ (1 GiB RAM)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic notes:
 * - Physical RAM from __kernel_end up to 0x20000000 (512 MiB ceiling, safely
 *   below any Raspberry Pi GPU memory split) is divided into 4 KiB page frames
 *   tracked by a compact bitmap (1 bit per page: 0 = free, 1 = allocated).
 * - On top of the physical allocator, we carve a 4 MiB kernel heap managed by
 *   a doubly-coalescing free-list block allocator so drivers, FAT32 buffers,
 *   and DOS INT 21h memory services (AH=48h/49h) can allocate dynamic memory.
 */

#include "ra/mm.h"
#include "ra/smp.h"
#include "ra/string.h"

extern uint8_t __kernel_end[];

/* Manage up to 256 MiB of contiguous physical RAM (65,536 x 4 KiB pages) */
#define PMM_MAX_PAGES     65536UL
#define PMM_BITMAP_WORDS  (PMM_MAX_PAGES / 64UL)
#define PMM_CEILING_ADDR  0x20000000UL /* Safe upper bound below GPU split */

/* Initial kernel heap size: 4 MiB (1024 pages) */
#define KHEAP_PAGES       1024UL
#define KHEAP_MAGIC       0x52414850U /* "RAHP" */

typedef struct heap_block {
    uint32_t           magic;
    uint32_t           is_free;
    size_t             size; /* Usable payload bytes */
    struct heap_block *next;
} heap_block_t;

static uint64_t      pmm_bitmap[PMM_BITMAP_WORDS];
static uintptr_t     pmm_base_addr  = 0;
static uint64_t      pmm_page_count = 0;
static uint64_t      pmm_free_count = 0;
static ra_spinlock_t pmm_lock       = RA_SPINLOCK_INIT;

static heap_block_t *kheap_head     = NULL;
static size_t        kheap_total    = 0;
static ra_spinlock_t kheap_lock     = RA_SPINLOCK_INIT;

static inline bool bitmap_test(size_t idx)
{
    return (pmm_bitmap[idx / 64] & (1ULL << (idx % 64))) != 0;
}

static inline void bitmap_set(size_t idx)
{
    pmm_bitmap[idx / 64] |= (1ULL << (idx % 64));
}

static inline void bitmap_clear(size_t idx)
{
    pmm_bitmap[idx / 64] &= ~(1ULL << (idx % 64));
}

void mm_init(void)
{
    /* Align start of managed physical pages to 4 KiB right after the kernel */
    pmm_base_addr = RA_ALIGN_UP((uintptr_t)__kernel_end, RA_PAGE_SIZE);

    if (pmm_base_addr >= PMM_CEILING_ADDR) {
        pmm_page_count = 0;
        pmm_free_count = 0;
        return;
    }

    uint64_t avail_pages = (PMM_CEILING_ADDR - pmm_base_addr) / RA_PAGE_SIZE;
    pmm_page_count = RA_MIN(avail_pages, (uint64_t)PMM_MAX_PAGES);
    pmm_free_count = pmm_page_count;

    memset(pmm_bitmap, 0, sizeof(pmm_bitmap));

    /* Reserve a 4 MiB contiguous block for the initial kernel heap */
    void *heap_mem = pmm_alloc_pages(KHEAP_PAGES);
    if (heap_mem != NULL) {
        kheap_total = KHEAP_PAGES * RA_PAGE_SIZE;
        kheap_head = (heap_block_t *)heap_mem;
        kheap_head->magic   = KHEAP_MAGIC;
        kheap_head->is_free = 1;
        kheap_head->size    = kheap_total - sizeof(heap_block_t);
        kheap_head->next    = NULL;
    }
}

void *pmm_alloc_pages(size_t count)
{
    if (count == 0 || count > pmm_page_count) {
        return NULL;
    }

    ra_spin_lock(&pmm_lock);

    size_t run = 0;
    size_t start_idx = 0;
    for (size_t i = 0; i < pmm_page_count; i++) {
        if (!bitmap_test(i)) {
            if (run == 0) {
                start_idx = i;
            }
            run++;
            if (run == count) {
                for (size_t j = start_idx; j < start_idx + count; j++) {
                    bitmap_set(j);
                }
                pmm_free_count -= count;
                ra_spin_unlock(&pmm_lock);
                return (void *)(pmm_base_addr + start_idx * RA_PAGE_SIZE);
            }
        } else {
            run = 0;
        }
    }

    ra_spin_unlock(&pmm_lock);
    return NULL;
}

void *pmm_alloc_page(void)
{
    return pmm_alloc_pages(1);
}

void pmm_free_pages(void *page_addr, size_t count)
{
    if (!page_addr || count == 0) {
        return;
    }
    uintptr_t addr = (uintptr_t)page_addr;
    if (addr < pmm_base_addr || (addr % RA_PAGE_SIZE) != 0) {
        return;
    }

    size_t start_idx = (addr - pmm_base_addr) / RA_PAGE_SIZE;
    if (start_idx + count > pmm_page_count) {
        return;
    }

    ra_spin_lock(&pmm_lock);
    for (size_t i = start_idx; i < start_idx + count; i++) {
        if (bitmap_test(i)) {
            bitmap_clear(i);
            pmm_free_count++;
        }
    }
    ra_spin_unlock(&pmm_lock);
}

void pmm_free_page(void *page_addr)
{
    pmm_free_pages(page_addr, 1);
}

void *kmalloc(size_t size)
{
    if (size == 0 || !kheap_head) {
        return NULL;
    }

    /* Keep all allocations 16-byte aligned for AArch64 ABI compliance */
    size_t req = RA_ALIGN_UP(size, 16);

    ra_spin_lock(&kheap_lock);

    heap_block_t *curr = kheap_head;
    while (curr != NULL) {
        if (curr->magic != KHEAP_MAGIC) {
            break;
        }
        if (curr->is_free && curr->size >= req) {
            /* Split block if remaining space can hold another header + 16 B */
            if (curr->size >= req + sizeof(heap_block_t) + 16) {
                heap_block_t *next_blk = (heap_block_t *)((uint8_t *)(curr + 1) + req);
                next_blk->magic   = KHEAP_MAGIC;
                next_blk->is_free = 1;
                next_blk->size    = curr->size - req - sizeof(heap_block_t);
                next_blk->next    = curr->next;

                curr->size = req;
                curr->next = next_blk;
            }
            curr->is_free = 0;
            ra_spin_unlock(&kheap_lock);
            return (void *)(curr + 1);
        }
        curr = curr->next;
    }

    ra_spin_unlock(&kheap_lock);
    return NULL;
}

void *kcalloc(size_t nmemb, size_t size)
{
    size_t total = nmemb * size;
    if (nmemb != 0 && total / nmemb != size) {
        return NULL;
    }
    void *p = kmalloc(total);
    if (p) {
        memset(p, 0, total);
    }
    return p;
}

void kfree(void *ptr)
{
    if (!ptr) {
        return;
    }

    ra_spin_lock(&kheap_lock);

    heap_block_t *blk = ((heap_block_t *)ptr) - 1;
    if (blk->magic != KHEAP_MAGIC) {
        ra_spin_unlock(&kheap_lock);
        return;
    }
    blk->is_free = 1;

    /* Coalesce adjacent free blocks across the list to prevent fragmentation */
    heap_block_t *curr = kheap_head;
    while (curr && curr->next) {
        if (curr->is_free && curr->next->is_free) {
            curr->size += sizeof(heap_block_t) + curr->next->size;
            curr->next = curr->next->next;
        } else {
            curr = curr->next;
        }
    }

    ra_spin_unlock(&kheap_lock);
}

void mm_get_stats(mm_stats_t *out)
{
    if (!out) {
        return;
    }

    out->total_pages = pmm_page_count;
    out->free_pages  = pmm_free_count;
    out->used_pages  = pmm_page_count - pmm_free_count;
    out->heap_total_bytes = kheap_total;

    uint64_t used = 0;
    uint64_t free_b = 0;

    ra_spin_lock(&kheap_lock);
    heap_block_t *curr = kheap_head;
    while (curr && curr->magic == KHEAP_MAGIC) {
        if (curr->is_free) {
            free_b += curr->size;
        } else {
            used += curr->size;
        }
        curr = curr->next;
    }
    ra_spin_unlock(&kheap_lock);

    out->heap_used_bytes = used;
    out->heap_free_bytes = free_b;
}
