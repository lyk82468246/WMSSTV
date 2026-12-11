/*
 * sstv_tx.cpp -- Fixed-point streaming SSTV transmitter (zero cumulative slant)
 *
 * Uses 64-bit exact microsecond segment timelines compared against
 * (sample_idx * 1,000,000) to guarantee strictly zero cumulative rounding drift
 * across all 10 modes, while delegating all waveform synthesis to dsp_hal.
 *
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#include "sstv_tx.h"
#include "../../dsp_hal/cpu_probe.h"

#include <stdlib.h>
#include <string.h>

typedef enum tx_seg_kind_t {
	TX_SEG_TONE  = 0,
	TX_SEG_SCAN  = 1
} tx_seg_kind_t;

typedef struct tx_segment_t {
	tx_seg_kind_t kind;
	uint32_t      duration_us;
	uint32_t      tone_hz;     /* Used when kind == TX_SEG_TONE */
	uint8_t      *scan_buf;    /* Points to tx->scan_values when kind == TX_SEG_SCAN */
	uint16_t      scan_pixels; /* Number of pixel entries in scan_buf */
} tx_segment_t;

#define TX_MAX_LINE_SEGS 10

typedef enum tx_phase_t {
	TX_PHASE_IDLE   = 0,
	TX_PHASE_HEADER = 1,
	TX_PHASE_PRE_SYNC = 2,
	TX_PHASE_LINES  = 3,
	TX_PHASE_DONE   = 4
} tx_phase_t;

struct wmsstv_sstv_tx_t {
	uint32_t                       sample_rate;
	const wmsstv_sstv_mode_spec_t *spec;
	const uint8_t                 *rgb_image;
	uint16_t                       img_w;
	uint16_t                       img_h;
	int16_t                        gain_q15;

	/* DDS continuous phase accumulator */
	uint32_t                       phase_acc;

	/* Exact 64-bit timeline tracking */
	tx_phase_t                     phase;
	uint64_t                       sample_idx;
	uint64_t                       seg_start_us;
	uint64_t                       seg_end_us;

	/* Sub-segment queues */
	int                            hdr_step;
	uint16_t                       cur_sync_line;
	int                            cur_line_seg;
	int                            num_line_segs;
	tx_segment_t                   line_segs[TX_MAX_LINE_SEGS];

	/* Active segment state */
	tx_segment_t                   active_seg;

	/* Pre-extracted per-line component buffers (heap member, zero stack bloat) */
	uint8_t                        comp_buf[4][WMSSTV_SSTV_MAX_WIDTH];
};

static WMSSTV_INLINE uint32_t freq_q8_to_phase_inc(uint32_t freq_q8, uint32_t sample_rate)
{
	/* phase_inc = round((freq_q8 / 256) * 2^32 / sample_rate)
	 *           = ((freq_q8 << 24) + sample_rate/2) / sample_rate */
	uint64_t num = ((uint64_t)freq_q8 << 24) + (uint64_t)(sample_rate >> 1);
	return (uint32_t)(num / (uint64_t)sample_rate);
}

static WMSSTV_INLINE uint32_t pixel_to_freq_q8(uint8_t val)
{
	/* freq_hz = 1500 + (800 * val) / 255 -> in Q8: (1500<<8) + (800*256*val + 127)/255 */
	return (uint32_t)(WMSSTV_FREQ_BLACK << 8) + (uint32_t)((204800U * (uint32_t)val + 127U) / 255U);
}

static void sample_rgb_pixel(
	const wmsstv_sstv_tx_t *tx,
	uint16_t                dst_x,
	uint16_t                dst_y,
	uint8_t                *r,
	uint8_t                *g,
	uint8_t                *b)
{
	uint32_t sx = ((uint32_t)dst_x * (uint32_t)tx->img_w) / (uint32_t)tx->spec->width;
	uint32_t sy = ((uint32_t)dst_y * (uint32_t)tx->img_h) / (uint32_t)tx->spec->height;
	const uint8_t *p;
	if (sx >= tx->img_w) { sx = (uint32_t)tx->img_w - 1U; }
	if (sy >= tx->img_h) { sy = (uint32_t)tx->img_h - 1U; }
	p = tx->rgb_image + ((size_t)sy * (size_t)tx->img_w + (size_t)sx) * 3U;
	*r = p[0];
	*g = p[1];
	*b = p[2];
}

static void add_tone_seg(wmsstv_sstv_tx_t *tx, uint32_t dur_us, uint32_t freq_hz)
{
	tx_segment_t *s = &tx->line_segs[tx->num_line_segs++];
	s->kind        = TX_SEG_TONE;
	s->duration_us = dur_us;
	s->tone_hz     = freq_hz;
	s->scan_buf    = NULL;
	s->scan_pixels = 0U;
}

static void add_scan_seg(wmsstv_sstv_tx_t *tx, uint32_t dur_us, uint8_t *buf, uint16_t pixels)
{
	tx_segment_t *s = &tx->line_segs[tx->num_line_segs++];
	s->kind        = TX_SEG_SCAN;
	s->duration_us = dur_us;
	s->tone_hz     = 0U;
	s->scan_buf    = buf;
	s->scan_pixels = pixels;
}

static void prepare_line_segments(wmsstv_sstv_tx_t *tx, uint16_t sync_line)
{
	const wmsstv_sstv_mode_spec_t *sp = tx->spec;
	uint16_t x;
	uint8_t  r, g, b;

	tx->num_line_segs = 0;
	tx->cur_line_seg  = 0;

	switch (sp->family) {
	case WMSSTV_FAMILY_MARTIN:
		/* Extract G, B, R rows */
		for (x = 0; x < sp->width; ++x) {
			sample_rgb_pixel(tx, x, sync_line, &r, &g, &b);
			tx->comp_buf[0][x] = g;
			tx->comp_buf[1][x] = b;
			tx->comp_buf[2][x] = r;
		}
		add_tone_seg(tx, sp->sync_us,  WMSSTV_FREQ_SYNC);
		add_tone_seg(tx, sp->porch_us, WMSSTV_FREQ_BLACK);
		add_scan_seg(tx, sp->scan_y_us, tx->comp_buf[0], sp->width);
		add_tone_seg(tx, sp->sep_us,   WMSSTV_FREQ_BLACK);
		add_scan_seg(tx, sp->scan_y_us, tx->comp_buf[1], sp->width);
		add_tone_seg(tx, sp->sep_us,   WMSSTV_FREQ_BLACK);
		add_scan_seg(tx, sp->scan_y_us, tx->comp_buf[2], sp->width);
		add_tone_seg(tx, sp->sep_us,   WMSSTV_FREQ_BLACK);
		break;

	case WMSSTV_FAMILY_SCOTTIE:
		/* Scottie line order: Sep, G, Sep, B, Sync, Porch, R */
		for (x = 0; x < sp->width; ++x) {
			sample_rgb_pixel(tx, x, sync_line, &r, &g, &b);
			tx->comp_buf[0][x] = g;
			tx->comp_buf[1][x] = b;
			tx->comp_buf[2][x] = r;
		}
		add_tone_seg(tx, sp->sep_us,   WMSSTV_FREQ_BLACK);
		add_scan_seg(tx, sp->scan_y_us, tx->comp_buf[0], sp->width);
		add_tone_seg(tx, sp->sep_us,   WMSSTV_FREQ_BLACK);
		add_scan_seg(tx, sp->scan_y_us, tx->comp_buf[1], sp->width);
		add_tone_seg(tx, sp->sync_us,  WMSSTV_FREQ_SYNC);
		add_tone_seg(tx, sp->porch_us, WMSSTV_FREQ_BLACK);
		add_scan_seg(tx, sp->scan_y_us, tx->comp_buf[2], sp->width);
		break;

	case WMSSTV_FAMILY_ROBOT36:
		{
			uint16_t pair_y0 = (uint16_t)(sync_line & ~1U);
			uint16_t pair_y1 = (uint16_t)(pair_y0 + 1U);
			int      is_even = ((sync_line & 1U) == 0U) ? 1 : 0;
			if (pair_y1 >= sp->height) {
				pair_y1 = (uint16_t)(sp->height - 1U);
			}
			for (x = 0; x < sp->width; ++x) {
				uint8_t yv, cr0, cb0, y1_tmp, cr1, cb1;
				sample_rgb_pixel(tx, x, sync_line, &r, &g, &b);
				wmsstv_rgb_to_ycbcr(r, g, b, &yv, &cr0, &cb0);
				tx->comp_buf[0][x] = yv;

				/* Average chroma over even/odd row pair */
				sample_rgb_pixel(tx, x, pair_y0, &r, &g, &b);
				wmsstv_rgb_to_ycbcr(r, g, b, &y1_tmp, &cr0, &cb0);
				sample_rgb_pixel(tx, x, pair_y1, &r, &g, &b);
				wmsstv_rgb_to_ycbcr(r, g, b, &y1_tmp, &cr1, &cb1);
				if (is_even) {
					tx->comp_buf[1][x] = (uint8_t)(((uint32_t)cr0 + (uint32_t)cr1 + 1U) >> 1);
				} else {
					tx->comp_buf[1][x] = (uint8_t)(((uint32_t)cb0 + (uint32_t)cb1 + 1U) >> 1);
				}
			}
			add_tone_seg(tx, sp->sync_us,      WMSSTV_FREQ_SYNC);
			add_tone_seg(tx, sp->porch_us,     WMSSTV_FREQ_BLACK);
			add_scan_seg(tx, sp->scan_y_us,    tx->comp_buf[0], sp->width);
			add_tone_seg(tx, sp->sep_us,       is_even ? WMSSTV_FREQ_BLACK : WMSSTV_FREQ_WHITE);
			add_tone_seg(tx, sp->sep_porch_us, WMSSTV_FREQ_MID);
			add_scan_seg(tx, sp->scan_c_us,    tx->comp_buf[1], sp->width);
		}
		break;

	case WMSSTV_FAMILY_ROBOT72:
		for (x = 0; x < sp->width; ++x) {
			uint8_t yv, cr, cb;
			sample_rgb_pixel(tx, x, sync_line, &r, &g, &b);
			wmsstv_rgb_to_ycbcr(r, g, b, &yv, &cr, &cb);
			tx->comp_buf[0][x] = yv;
			tx->comp_buf[1][x] = cr;
			tx->comp_buf[2][x] = cb;
		}
		add_tone_seg(tx, sp->sync_us,      WMSSTV_FREQ_SYNC);
		add_tone_seg(tx, sp->porch_us,     WMSSTV_FREQ_BLACK);
		add_scan_seg(tx, sp->scan_y_us,    tx->comp_buf[0], sp->width);
		add_tone_seg(tx, sp->sep_us,       WMSSTV_FREQ_BLACK);
		add_tone_seg(tx, sp->sep_porch_us, WMSSTV_FREQ_MID);
		add_scan_seg(tx, sp->scan_c_us,    tx->comp_buf[1], sp->width);
		add_tone_seg(tx, sp->sep_us,       WMSSTV_FREQ_WHITE);
		add_tone_seg(tx, sp->sep_porch_us, WMSSTV_FREQ_MID);
		add_scan_seg(tx, sp->scan_c_us,    tx->comp_buf[2], sp->width);
		break;

	case WMSSTV_FAMILY_PD:
		{
			uint16_t y0_row = (uint16_t)(sync_line * 2U);
			uint16_t y1_row = (uint16_t)(y0_row + 1U);
			if (y1_row >= sp->height) {
				y1_row = (uint16_t)(sp->height - 1U);
			}
			for (x = 0; x < sp->width; ++x) {
				uint8_t y0, cr0, cb0, y1, cr1, cb1;
				sample_rgb_pixel(tx, x, y0_row, &r, &g, &b);
				wmsstv_rgb_to_ycbcr(r, g, b, &y0, &cr0, &cb0);
				sample_rgb_pixel(tx, x, y1_row, &r, &g, &b);
				wmsstv_rgb_to_ycbcr(r, g, b, &y1, &cr1, &cb1);
				tx->comp_buf[0][x] = y0;
				tx->comp_buf[1][x] = (uint8_t)(((uint32_t)cr0 + (uint32_t)cr1 + 1U) >> 1);
				tx->comp_buf[2][x] = (uint8_t)(((uint32_t)cb0 + (uint32_t)cb1 + 1U) >> 1);
				tx->comp_buf[3][x] = y1;
			}
			add_tone_seg(tx, sp->sync_us,   WMSSTV_FREQ_SYNC);
			add_tone_seg(tx, sp->porch_us,  WMSSTV_FREQ_BLACK);
			add_scan_seg(tx, sp->scan_y_us, tx->comp_buf[0], sp->width);
			add_scan_seg(tx, sp->scan_c_us, tx->comp_buf[1], sp->width);
			add_scan_seg(tx, sp->scan_c_us, tx->comp_buf[2], sp->width);
			add_scan_seg(tx, sp->scan_y_us, tx->comp_buf[3], sp->width);
		}
		break;
	}
}

static int advance_segment(wmsstv_sstv_tx_t *tx)
{
	const wmsstv_sstv_mode_spec_t *sp = tx->spec;

	tx->seg_start_us = tx->seg_end_us;

	if (tx->phase == TX_PHASE_HEADER) {
		/* Header steps:
		 * 0: Leader 1 (1900 Hz, 300 ms)
		 * 1: Break    (1200 Hz,  10 ms)
		 * 2: Leader 2 (1900 Hz, 300 ms)
		 * 3: VIS Start(1200 Hz,  30 ms)
		 * 4..10: VIS bits 0..6 (LSB first, 30 ms)
		 * 11: Even parity bit (30 ms)
		 * 12: VIS Stop (1200 Hz, 30 ms)
		 */
		int step = tx->hdr_step++;
		tx->active_seg.kind        = TX_SEG_TONE;
		tx->active_seg.scan_buf    = NULL;
		tx->active_seg.scan_pixels = 0U;

		if (step == 0 || step == 2) {
			tx->active_seg.duration_us = WMSSTV_HDR_LEADER1_US;
			tx->active_seg.tone_hz     = WMSSTV_FREQ_LEADER;
		} else if (step == 1) {
			tx->active_seg.duration_us = WMSSTV_HDR_BREAK_US;
			tx->active_seg.tone_hz     = WMSSTV_FREQ_SYNC;
		} else if (step == 3 || step == 12) {
			tx->active_seg.duration_us = WMSSTV_HDR_VIS_BIT_US;
			tx->active_seg.tone_hz     = WMSSTV_FREQ_SYNC;
		} else if (step >= 4 && step <= 10) {
			uint8_t bit = (uint8_t)((sp->vis_code >> (step - 4)) & 1U);
			tx->active_seg.duration_us = WMSSTV_HDR_VIS_BIT_US;
			tx->active_seg.tone_hz     = bit ? WMSSTV_FREQ_VIS_ONE : WMSSTV_FREQ_VIS_ZERO;
		} else if (step == 11) {
			uint8_t parity = wmsstv_sstv_vis_even_parity(sp->vis_code);
			tx->active_seg.duration_us = WMSSTV_HDR_VIS_BIT_US;
			tx->active_seg.tone_hz     = parity ? WMSSTV_FREQ_VIS_ONE : WMSSTV_FREQ_VIS_ZERO;
		} else {
			/* Header complete -> Scottie initial 9 ms sync or first image line */
			if (sp->family == WMSSTV_FAMILY_SCOTTIE) {
				tx->phase = TX_PHASE_PRE_SYNC;
				tx->active_seg.kind        = TX_SEG_TONE;
				tx->active_seg.duration_us = sp->sync_us;
				tx->active_seg.tone_hz     = WMSSTV_FREQ_SYNC;
				tx->seg_end_us             = tx->seg_start_us + tx->active_seg.duration_us;
				return 1;
			}
			tx->phase         = TX_PHASE_LINES;
			tx->cur_sync_line = 0U;
			prepare_line_segments(tx, 0U);
			tx->active_seg    = tx->line_segs[tx->cur_line_seg++];
			tx->seg_end_us    = tx->seg_start_us + tx->active_seg.duration_us;
			return 1;
		}
		tx->seg_end_us = tx->seg_start_us + tx->active_seg.duration_us;
		return 1;
	}

	if (tx->phase == TX_PHASE_PRE_SYNC) {
		tx->phase         = TX_PHASE_LINES;
		tx->cur_sync_line = 0U;
		prepare_line_segments(tx, 0U);
		tx->active_seg    = tx->line_segs[tx->cur_line_seg++];
		tx->seg_end_us    = tx->seg_start_us + tx->active_seg.duration_us;
		return 1;
	}

	if (tx->phase == TX_PHASE_LINES) {
		if (tx->cur_line_seg < tx->num_line_segs) {
			tx->active_seg = tx->line_segs[tx->cur_line_seg++];
			tx->seg_end_us = tx->seg_start_us + tx->active_seg.duration_us;
			return 1;
		}
		tx->cur_sync_line += 1U;
		if (tx->cur_sync_line < sp->sync_lines) {
			prepare_line_segments(tx, tx->cur_sync_line);
			tx->active_seg = tx->line_segs[tx->cur_line_seg++];
			tx->seg_end_us = tx->seg_start_us + tx->active_seg.duration_us;
			return 1;
		}
		tx->phase = TX_PHASE_DONE;
		return 0;
	}

	return 0;
}

extern "C" wmsstv_sstv_tx_t *wmsstv_sstv_tx_create(uint32_t sample_rate)
{
	wmsstv_sstv_tx_t *tx = NULL;
	if (sample_rate < 8000U || sample_rate > 48000U) {
		return NULL;
	}
	tx = (wmsstv_sstv_tx_t *)calloc(1, sizeof(wmsstv_sstv_tx_t));
	if (tx == NULL) {
		return NULL;
	}
	tx->sample_rate = sample_rate;
	tx->phase       = TX_PHASE_IDLE;
	wmsstv_dsp_init();
	return tx;
}

extern "C" void wmsstv_sstv_tx_destroy(wmsstv_sstv_tx_t *tx)
{
	if (tx != NULL) {
		free(tx);
	}
}

extern "C" int wmsstv_sstv_tx_start(
	wmsstv_sstv_tx_t      *tx,
	wmsstv_sstv_mode_id_t  mode,
	const uint8_t         *rgb24_image,
	uint16_t               image_width,
	uint16_t               image_height,
	int16_t                gain_q15)
{
	const wmsstv_sstv_mode_spec_t *sp;

	if (tx == NULL || rgb24_image == NULL || image_width == 0U || image_height == 0U) {
		return 0;
	}
	sp = wmsstv_sstv_get_mode_spec(mode);
	if (sp == NULL) {
		return 0;
	}

	tx->spec          = sp;
	tx->rgb_image     = rgb24_image;
	tx->img_w         = image_width;
	tx->img_h         = image_height;
	tx->gain_q15      = (gain_q15 > 0) ? gain_q15 : 26000;
	tx->phase_acc     = 0U;
	tx->phase         = TX_PHASE_HEADER;
	tx->sample_idx    = 0ULL;
	tx->seg_start_us  = 0ULL;
	tx->seg_end_us    = 0ULL;
	tx->hdr_step      = 0;
	tx->cur_sync_line = 0U;
	tx->cur_line_seg  = 0;
	tx->num_line_segs = 0;

	advance_segment(tx);
	return 1;
}

extern "C" int32_t wmsstv_sstv_tx_generate(
	wmsstv_sstv_tx_t *tx,
	int16_t          *pcm_out,
	int32_t           max_samples)
{
	const wmsstv_dsp_vtable_t *vt;
	int32_t  written = 0;
	uint64_t fs;

	if (tx == NULL || pcm_out == NULL || max_samples <= 0) {
		return 0;
	}
	if (tx->phase == TX_PHASE_IDLE || tx->phase == TX_PHASE_DONE) {
		return 0;
	}

	vt = wmsstv_dsp_get_vtable();
	fs = (uint64_t)tx->sample_rate;

	while (written < max_samples && tx->phase != TX_PHASE_DONE) {
		/* Exact sample index where current segment finishes:
		 * sample n belongs to current segment while (2*n + 1) * 500000 < seg_end_us * Fs */
		uint64_t seg_end_sample = (tx->seg_end_us * fs + 500000ULL) / 1000000ULL;
		if (tx->sample_idx >= seg_end_sample) {
			if (!advance_segment(tx)) {
				break;
			}
			continue;
		}

		if (tx->active_seg.kind == TX_SEG_TONE) {
			uint64_t avail = seg_end_sample - tx->sample_idx;
			int32_t  chunk = max_samples - written;
			uint32_t pinc;
			if ((uint64_t)chunk > avail) {
				chunk = (int32_t)avail;
			}
			pinc = freq_q8_to_phase_inc(tx->active_seg.tone_hz << 8, tx->sample_rate);
			vt->dds_sine_q15(&tx->phase_acc, pinc, tx->gain_q15, pcm_out + written, chunk);
			written        += chunk;
			tx->sample_idx += (uint64_t)chunk;
		} else {
			/* TX_SEG_SCAN: evaluate exact pixel at each sample midpoint */
			uint64_t dur_scaled = (uint64_t)tx->active_seg.duration_us * fs;
			uint64_t start_scaled = tx->seg_start_us * fs;
			uint32_t n_pixels = (uint32_t)tx->active_seg.scan_pixels;

			while (written < max_samples && tx->sample_idx < seg_end_sample) {
				uint64_t cur_scaled = tx->sample_idx * 1000000ULL + 500000ULL;
				uint64_t rel_scaled = (cur_scaled > start_scaled) ? (cur_scaled - start_scaled) : 0ULL;
				uint32_t px = (uint32_t)((rel_scaled * (uint64_t)n_pixels) / dur_scaled);
				uint32_t pinc;
				if (px >= n_pixels) {
					px = n_pixels - 1U;
				}
				pinc = freq_q8_to_phase_inc(pixel_to_freq_q8(tx->active_seg.scan_buf[px]), tx->sample_rate);
				vt->dds_sine_q15(&tx->phase_acc, pinc, tx->gain_q15, pcm_out + written, 1);
				written        += 1;
				tx->sample_idx += 1ULL;
			}
		}
	}

	return written;
}

extern "C" int wmsstv_sstv_tx_is_finished(const wmsstv_sstv_tx_t *tx)
{
	if (tx == NULL) {
		return 1;
	}
	return (tx->phase == TX_PHASE_DONE) ? 1 : 0;
}

extern "C" uint64_t wmsstv_sstv_tx_total_samples(const wmsstv_sstv_tx_t *tx)
{
	uint64_t total_us;
	if (tx == NULL || tx->spec == NULL) {
		return 0ULL;
	}
	/* Header = 300 + 10 + 300 + 10*30 = 910 ms = 910000 us */
	total_us = 910000ULL + (uint64_t)tx->spec->sync_lines * (uint64_t)tx->spec->line_period_us;
	if (tx->spec->family == WMSSTV_FAMILY_SCOTTIE) {
		total_us += (uint64_t)tx->spec->sync_us;
	}
	return (total_us * (uint64_t)tx->sample_rate + 500000ULL) / 1000000ULL;
}
