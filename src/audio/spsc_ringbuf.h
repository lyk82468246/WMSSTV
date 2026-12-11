/*
 * spsc_ringbuf.h -- Lock-free Single-Producer Single-Consumer (SPSC) PCM ring buffer
 *
 * Strictly VC++ 9.0 (C89/C++98) compatible; uses Win32/WinCE Interlocked*
 * full memory-barrier operations so weak-ordered ARM (ARMV4I/ARMv5/ARMv7)
 * cores observe PCM writes before head/tail publication without <atomic>.
 *
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_SPSC_RINGBUF_H
#define WMSSTV_SPSC_RINGBUF_H

#include "../common/compat_types.h"
#include <windows.h>
#include <stdlib.h>
#include <string.h>

WMSSTV_EXTERN_C_BEGIN

typedef struct wmsstv_spsc_ringbuf_t {
	int16_t      *data;
	uint32_t      capacity; /* Always a power of 2 */
	uint32_t      mask;     /* capacity - 1 */
	volatile LONG head;     /* Producer write cursor (monotonic mod 2^32) */
	int32_t       pad0[15]; /* Separate producer/consumer cache lines */
	volatile LONG tail;     /* Consumer read cursor (monotonic mod 2^32) */
	int32_t       pad1[15];
} wmsstv_spsc_ringbuf_t;

static WMSSTV_INLINE int wmsstv_spsc_is_pow2(uint32_t v)
{
	return (v >= 2U) && ((v & (v - 1U)) == 0U);
}

static WMSSTV_INLINE uint32_t wmsstv_spsc_load_acquire(volatile LONG *ptr)
{
	/* InterlockedCompareExchange(p, 0, 0) acts as a full barrier load on x86 and ARM WinCE. */
	return (uint32_t)InterlockedCompareExchange((LONG *)ptr, 0, 0);
}

static WMSSTV_INLINE void wmsstv_spsc_store_release(volatile LONG *ptr, uint32_t val)
{
	/* InterlockedExchange acts as a full release barrier on x86 and ARM WinCE. */
	InterlockedExchange((LONG *)ptr, (LONG)val);
}

static WMSSTV_INLINE int wmsstv_spsc_init(wmsstv_spsc_ringbuf_t *rb, uint32_t capacity_samples)
{
	if (rb == NULL || !wmsstv_spsc_is_pow2(capacity_samples)) {
		return 0;
	}
	memset(rb, 0, sizeof(*rb));
	rb->data = (int16_t *)calloc(capacity_samples, sizeof(int16_t));
	if (rb->data == NULL) {
		return 0;
	}
	rb->capacity = capacity_samples;
	rb->mask = capacity_samples - 1U;
	rb->head = 0;
	rb->tail = 0;
	return 1;
}

static WMSSTV_INLINE void wmsstv_spsc_destroy(wmsstv_spsc_ringbuf_t *rb)
{
	if (rb == NULL) {
		return;
	}
	if (rb->data != NULL) {
		free(rb->data);
		rb->data = NULL;
	}
	rb->capacity = 0;
	rb->mask = 0;
	rb->head = 0;
	rb->tail = 0;
}

/* Reset cursors only when producer and consumer threads are quiesced. */
static WMSSTV_INLINE void wmsstv_spsc_reset(wmsstv_spsc_ringbuf_t *rb)
{
	if (rb == NULL) {
		return;
	}
	wmsstv_spsc_store_release(&rb->head, 0U);
	wmsstv_spsc_store_release(&rb->tail, 0U);
}

static WMSSTV_INLINE uint32_t wmsstv_spsc_available_read(const wmsstv_spsc_ringbuf_t *rb)
{
	uint32_t head;
	uint32_t tail;
	if (rb == NULL || rb->data == NULL) {
		return 0U;
	}
	head = wmsstv_spsc_load_acquire((volatile LONG *)&rb->head);
	tail = wmsstv_spsc_load_acquire((volatile LONG *)&rb->tail);
	return (uint32_t)(head - tail);
}

static WMSSTV_INLINE uint32_t wmsstv_spsc_available_write(const wmsstv_spsc_ringbuf_t *rb)
{
	uint32_t used;
	if (rb == NULL || rb->data == NULL) {
		return 0U;
	}
	used = wmsstv_spsc_available_read(rb);
	if (used >= rb->capacity) {
		return 0U;
	}
	return rb->capacity - used;
}

/* Producer-only: returns number of samples actually written (0..count). */
static WMSSTV_INLINE uint32_t wmsstv_spsc_write(
	wmsstv_spsc_ringbuf_t *rb,
	const int16_t         *src,
	uint32_t               count)
{
	uint32_t head;
	uint32_t tail;
	uint32_t free_space;
	uint32_t to_write;
	uint32_t idx;
	uint32_t first_chunk;

	if (rb == NULL || rb->data == NULL || src == NULL || count == 0U) {
		return 0U;
	}

	head = (uint32_t)rb->head;
	tail = wmsstv_spsc_load_acquire(&rb->tail);
	free_space = rb->capacity - (uint32_t)(head - tail);
	to_write = (count < free_space) ? count : free_space;
	if (to_write == 0U) {
		return 0U;
	}

	idx = head & rb->mask;
	first_chunk = rb->capacity - idx;
	if (first_chunk > to_write) {
		first_chunk = to_write;
	}

	memcpy(rb->data + idx, src, (size_t)first_chunk * sizeof(int16_t));
	if (to_write > first_chunk) {
		memcpy(rb->data, src + first_chunk, (size_t)(to_write - first_chunk) * sizeof(int16_t));
	}

	wmsstv_spsc_store_release(&rb->head, head + to_write);
	return to_write;
}

/* Consumer-only: returns number of samples actually read (0..max_count). */
static WMSSTV_INLINE uint32_t wmsstv_spsc_read(
	wmsstv_spsc_ringbuf_t *rb,
	int16_t               *dst,
	uint32_t               max_count)
{
	uint32_t head;
	uint32_t tail;
	uint32_t avail;
	uint32_t to_read;
	uint32_t idx;
	uint32_t first_chunk;

	if (rb == NULL || rb->data == NULL || dst == NULL || max_count == 0U) {
		return 0U;
	}

	tail = (uint32_t)rb->tail;
	head = wmsstv_spsc_load_acquire(&rb->head);
	avail = (uint32_t)(head - tail);
	to_read = (max_count < avail) ? max_count : avail;
	if (to_read == 0U) {
		return 0U;
	}

	idx = tail & rb->mask;
	first_chunk = rb->capacity - idx;
	if (first_chunk > to_read) {
		first_chunk = to_read;
	}

	memcpy(dst, rb->data + idx, (size_t)first_chunk * sizeof(int16_t));
	if (to_read > first_chunk) {
		memcpy(dst + first_chunk, rb->data, (size_t)(to_read - first_chunk) * sizeof(int16_t));
	}

	wmsstv_spsc_store_release(&rb->tail, tail + to_read);
	return to_read;
}

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_SPSC_RINGBUF_H */
