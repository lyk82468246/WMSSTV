/*
 * sstv_tx.h -- Fixed-point streaming SSTV transmitter (zero cumulative slant)
 *
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_SSTV_TX_H
#define WMSSTV_SSTV_TX_H

#include "sstv_modes.h"

WMSSTV_EXTERN_C_BEGIN

typedef struct wmsstv_sstv_tx_t wmsstv_sstv_tx_t;

/* Create/destroy heap-allocated SSTV transmitter context. */
wmsstv_sstv_tx_t *wmsstv_sstv_tx_create(uint32_t sample_rate);
void              wmsstv_sstv_tx_destroy(wmsstv_sstv_tx_t *tx);

/* Begin transmitting an RGB24 image (row-major, 3 bytes/pixel, stride = width*3).
 * The caller must keep `rgb24_image` valid until generation finishes or reset.
 * `gain_q15`: output amplitude (e.g., 26000 for ~80% full scale).
 * Returns 1 on success, 0 on invalid arguments. */
int wmsstv_sstv_tx_start(
	wmsstv_sstv_tx_t      *tx,
	wmsstv_sstv_mode_id_t  mode,
	const uint8_t         *rgb24_image,
	uint16_t               image_width,
	uint16_t               image_height,
	int16_t                gain_q15);

/* Stream next block of 16-bit mono PCM samples into `pcm_out`.
 * Returns number of samples written (0 indicates transmission complete). */
int32_t wmsstv_sstv_tx_generate(
	wmsstv_sstv_tx_t *tx,
	int16_t          *pcm_out,
	int32_t           max_samples);

/* Returns 1 when all header + image samples have been generated. */
int wmsstv_sstv_tx_is_finished(const wmsstv_sstv_tx_t *tx);

/* Query estimated total sample count for the active transmission. */
uint64_t wmsstv_sstv_tx_total_samples(const wmsstv_sstv_tx_t *tx);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_SSTV_TX_H */
