/*
 * large_alloc.h -- WinCE 32 MB Slot-0 safe large-buffer allocator
 *
 * On Windows CE 5.x / Windows Mobile 5.0 / 6.x, allocations >= 2 MB via
 * VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS) are placed in the
 * shared large-memory region (0x42000000+) instead of consuming the 32 MB
 * per-process Slot-0 address space.
 *
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_LARGE_ALLOC_H
#define WMSSTV_LARGE_ALLOC_H

#include "../common/compat_types.h"

WMSSTV_EXTERN_C_BEGIN

#define WMSSTV_LARGE_ALLOC_THRESHOLD ((size_t)(2U * 1024U * 1024U))

typedef struct wmsstv_large_alloc_stats_t {
	size_t   active_count;
	size_t   active_bytes;
	size_t   virtual_alloc_count;
	size_t   heap_alloc_count;
	size_t   total_virtual_allocs;
} wmsstv_large_alloc_stats_t;

/* Allocate a buffer of `size` bytes (zero-initialized). Uses VirtualAlloc
 * reserve+commit when size >= WMSSTV_LARGE_ALLOC_THRESHOLD. Returns NULL on failure. */
void *wmsstv_large_alloc(size_t size);

/* Reallocate a buffer returned by wmsstv_large_alloc() (or allocate if ptr==NULL). */
void *wmsstv_large_realloc(void *ptr, size_t new_size);

/* Free a buffer previously returned by wmsstv_large_alloc(). Safe with NULL. */
void  wmsstv_large_free(void *ptr);

/* Query allocation metadata for diagnostics/tests. Returns non-zero if found. */
int   wmsstv_large_alloc_query(const void *ptr, size_t *out_size, int *out_is_virtual);

/* Snapshot global allocator counters for diagnostics/tests. */
void  wmsstv_large_alloc_get_stats(wmsstv_large_alloc_stats_t *out_stats);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_LARGE_ALLOC_H */
