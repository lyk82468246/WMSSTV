/*
 * large_alloc.cpp -- WinCE 32 MB Slot-0 safe large-buffer allocator
 *
 * Part of WMSSTV (GPLv2).
 */

#include "large_alloc.h"

#include <windows.h>
#include <stdlib.h>
#include <string.h>

#define WMSSTV_MAX_LARGE_SLOTS  64
#define WMSSTV_HEAP_HDR_MAGIC   ((size_t)0x574D5354UL)

struct large_slot_t {
	void  *ptr;
	size_t size;
	int    is_virtual;
};

static struct large_slot_t g_slots[WMSSTV_MAX_LARGE_SLOTS];
static CRITICAL_SECTION    g_lock;
static LONG                g_lock_state = 0; /* 0=uninit, 1=initializing, 2=ready */
static size_t              g_total_virtual_allocs = 0;
static size_t              g_heap_active_count = 0;
static size_t              g_heap_active_bytes = 0;

static void ensure_lock(void)
{
	if (g_lock_state == 2) {
		return;
	}
	if (InterlockedCompareExchange(&g_lock_state, 1, 0) == 0) {
		memset(g_slots, 0, sizeof(g_slots));
		InitializeCriticalSection(&g_lock);
		InterlockedExchange(&g_lock_state, 2);
	} else {
		while (g_lock_state != 2) {
			Sleep(0);
		}
	}
}

static int record_slot(void *ptr, size_t size, int is_virtual)
{
	int i;
	ensure_lock();
	EnterCriticalSection(&g_lock);
	for (i = 0; i < WMSSTV_MAX_LARGE_SLOTS; ++i) {
		if (g_slots[i].ptr == NULL) {
			g_slots[i].ptr = ptr;
			g_slots[i].size = size;
			g_slots[i].is_virtual = is_virtual;
			if (is_virtual) {
				g_total_virtual_allocs += 1;
			}
			LeaveCriticalSection(&g_lock);
			return 1;
		}
	}
	LeaveCriticalSection(&g_lock);
	return 0;
}

static int remove_slot(void *ptr, size_t *out_size, int *out_is_virtual)
{
	int i;
	ensure_lock();
	EnterCriticalSection(&g_lock);
	for (i = 0; i < WMSSTV_MAX_LARGE_SLOTS; ++i) {
		if (g_slots[i].ptr == ptr) {
			if (out_size != NULL) {
				*out_size = g_slots[i].size;
			}
			if (out_is_virtual != NULL) {
				*out_is_virtual = g_slots[i].is_virtual;
			}
			g_slots[i].ptr = NULL;
			g_slots[i].size = 0;
			g_slots[i].is_virtual = 0;
			LeaveCriticalSection(&g_lock);
			return 1;
		}
	}
	LeaveCriticalSection(&g_lock);
	return 0;
}

extern "C" void *wmsstv_large_alloc(size_t size)
{
	void *ptr = NULL;

	if (size == 0) {
		return NULL;
	}

	if (size >= WMSSTV_LARGE_ALLOC_THRESHOLD) {
		void *reserved = VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS);
		if (reserved == NULL) {
			return NULL;
		}
		ptr = VirtualAlloc(reserved, size, MEM_COMMIT, PAGE_READWRITE);
		if (ptr == NULL) {
			VirtualFree(reserved, 0, MEM_RELEASE);
			return NULL;
		}
		if (!record_slot(ptr, size, 1)) {
			VirtualFree(ptr, 0, MEM_RELEASE);
			return NULL;
		}
		return ptr;
	} else {
		size_t *hdr = (size_t *)calloc(1, size + sizeof(size_t) * 2U);
		if (hdr == NULL) {
			return NULL;
		}
		hdr[0] = WMSSTV_HEAP_HDR_MAGIC;
		hdr[1] = size;
		ensure_lock();
		EnterCriticalSection(&g_lock);
		g_heap_active_count += 1;
		g_heap_active_bytes += size;
		LeaveCriticalSection(&g_lock);
		return (void *)(hdr + 2);
	}
}

extern "C" void *wmsstv_large_realloc(void *ptr, size_t new_size)
{
	size_t old_size = 0;
	int    old_virt = 0;
	void  *new_ptr;

	if (ptr == NULL) {
		return wmsstv_large_alloc(new_size);
	}
	if (new_size == 0) {
		wmsstv_large_free(ptr);
		return NULL;
	}
	if (!wmsstv_large_alloc_query(ptr, &old_size, &old_virt)) {
		return NULL;
	}
	if (!old_virt && new_size < WMSSTV_LARGE_ALLOC_THRESHOLD) {
		size_t *old_hdr = ((size_t *)ptr) - 2;
		size_t *new_hdr = (size_t *)realloc(old_hdr, new_size + sizeof(size_t) * 2U);
		if (new_hdr == NULL) {
			return NULL;
		}
		new_hdr[0] = WMSSTV_HEAP_HDR_MAGIC;
		new_hdr[1] = new_size;
		ensure_lock();
		EnterCriticalSection(&g_lock);
		g_heap_active_bytes = g_heap_active_bytes - old_size + new_size;
		LeaveCriticalSection(&g_lock);
		return (void *)(new_hdr + 2);
	}
	new_ptr = wmsstv_large_alloc(new_size);
	if (new_ptr == NULL) {
		return NULL;
	}
	memcpy(new_ptr, ptr, (old_size < new_size) ? old_size : new_size);
	wmsstv_large_free(ptr);
	return new_ptr;
}

extern "C" void wmsstv_large_free(void *ptr)
{
	size_t size = 0;
	int    is_virtual = 0;

	if (ptr == NULL) {
		return;
	}

	if (remove_slot(ptr, &size, &is_virtual)) {
		WMSSTV_UNUSED(size);
		WMSSTV_UNUSED(is_virtual);
		VirtualFree(ptr, 0, MEM_RELEASE);
		return;
	}
	{
		size_t *hdr = ((size_t *)ptr) - 2;
		if (hdr[0] == WMSSTV_HEAP_HDR_MAGIC) {
			size_t sz = hdr[1];
			hdr[0] = 0;
			ensure_lock();
			EnterCriticalSection(&g_lock);
			if (g_heap_active_count > 0) g_heap_active_count -= 1;
			if (g_heap_active_bytes >= sz) g_heap_active_bytes -= sz;
			LeaveCriticalSection(&g_lock);
			free(hdr);
		}
	}
}

extern "C" int wmsstv_large_alloc_query(const void *ptr, size_t *out_size, int *out_is_virtual)
{
	int i;
	if (ptr == NULL) {
		return 0;
	}
	ensure_lock();
	EnterCriticalSection(&g_lock);
	for (i = 0; i < WMSSTV_MAX_LARGE_SLOTS; ++i) {
		if (g_slots[i].ptr == ptr) {
			if (out_size != NULL) {
				*out_size = g_slots[i].size;
			}
			if (out_is_virtual != NULL) {
				*out_is_virtual = g_slots[i].is_virtual;
			}
			LeaveCriticalSection(&g_lock);
			return 1;
		}
	}
	LeaveCriticalSection(&g_lock);
	{
		const size_t *hdr = ((const size_t *)ptr) - 2;
		if (hdr[0] == WMSSTV_HEAP_HDR_MAGIC) {
			if (out_size != NULL) *out_size = hdr[1];
			if (out_is_virtual != NULL) *out_is_virtual = 0;
			return 1;
		}
	}
	return 0;
}

extern "C" void wmsstv_large_alloc_get_stats(wmsstv_large_alloc_stats_t *out_stats)
{
	int i;
	if (out_stats == NULL) {
		return;
	}
	memset(out_stats, 0, sizeof(*out_stats));
	ensure_lock();
	EnterCriticalSection(&g_lock);
	for (i = 0; i < WMSSTV_MAX_LARGE_SLOTS; ++i) {
		if (g_slots[i].ptr != NULL) {
			out_stats->active_count += 1;
			out_stats->active_bytes += g_slots[i].size;
			out_stats->virtual_alloc_count += 1;
		}
	}
	out_stats->heap_alloc_count = g_heap_active_count;
	out_stats->active_count += g_heap_active_count;
	out_stats->active_bytes += g_heap_active_bytes;
	out_stats->total_virtual_allocs = g_total_virtual_allocs;
	LeaveCriticalSection(&g_lock);
}
