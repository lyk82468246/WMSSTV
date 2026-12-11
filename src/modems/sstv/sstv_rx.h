/*
 * sstv_rx.h -- Fixed-point streaming SSTV receiver with VIS detection,
 *              flywheel line sync, and automatic slant correction
 *
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_SSTV_RX_H
#define WMSSTV_SSTV_RX_H

#include "sstv_modes.h"

WMSSTV_EXTERN_C_BEGIN

typedef struct wmsstv_sstv_rx_t wmsstv_sstv_rx_t;

/* Receiver event callbacks (all pointers optional) */
typedef struct wmsstv_sstv_rx_callbacks_t {
	void (*on_vis_detected)(void *user_data, wmsstv_sstv_mode_id_t mode, uint8_t vis_code);
	void (*on_scanline_ready)(void *user_data, uint16_t y, const uint8_t *rgb24_row, uint16_t width);
	void (*on_image_complete)(void *user_data, wmsstv_sstv_mode_id_t mode, uint16_t width, uint16_t height);
	void (*on_status_update)(void *user_data, int32_t freq_hz, int sync_locked, int32_t slant_ppm);
	void *user_data;
} wmsstv_sstv_rx_callbacks_t;

typedef struct wmsstv_sstv_rx_status_t {
	wmsstv_sstv_mode_id_t active_mode;
	int                   receiving_image;
	int                   sync_locked;
	uint16_t              lines_received;
	uint16_t              total_lines;
	int32_t               current_freq_hz;
	int32_t               estimated_slant_ppm; /* Estimated TX/RX clock drift in PPM */
	int32_t               manual_freq_offset_hz;
	int32_t               manual_slant_ppm;
	uint32_t              sync_hits;
	uint32_t              sync_misses;
} wmsstv_sstv_rx_status_t;

/* Create/destroy heap-allocated SSTV receiver context. */
wmsstv_sstv_rx_t *wmsstv_sstv_rx_create(
	uint32_t                          sample_rate,
	const wmsstv_sstv_rx_callbacks_t *callbacks);

void wmsstv_sstv_rx_destroy(wmsstv_sstv_rx_t *rx);

/* Reset receiver back to VIS search state. */
void wmsstv_sstv_rx_reset(wmsstv_sstv_rx_t *rx);

/* Force a specific mode (bypassing VIS detection and locking directly onto line sync).
 * Pass WMSSTV_MODE_UNKNOWN to return to automatic VIS detection mode. */
int wmsstv_sstv_rx_force_mode(wmsstv_sstv_rx_t *rx, wmsstv_sstv_mode_id_t mode);

/* Optional manual frequency offset (Hz) and slant compensation (PPM). */
void wmsstv_sstv_rx_set_adjustments(
	wmsstv_sstv_rx_t *rx,
	int32_t           freq_offset_hz,
	int32_t           slant_ppm);

/* Enable/disable automatic slant correction (enabled by default). */
void wmsstv_sstv_rx_set_auto_slant(wmsstv_sstv_rx_t *rx, int enabled);

/* Feed streaming 16-bit mono PCM samples into receiver. */
void wmsstv_sstv_rx_feed(
	wmsstv_sstv_rx_t *rx,
	const int16_t    *pcm_in,
	int32_t           count);

/* Flush tail samples (e.g. end of WAV file) so final scanlines complete cleanly. */
void wmsstv_sstv_rx_flush(wmsstv_sstv_rx_t *rx);

/* Query current receiver status snapshot. */
void wmsstv_sstv_rx_get_status(
	const wmsstv_sstv_rx_t  *rx,
	wmsstv_sstv_rx_status_t *out_status);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_SSTV_RX_H */
