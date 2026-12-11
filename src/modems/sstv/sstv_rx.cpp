/*
 * sstv_rx.cpp -- Fixed-point streaming SSTV receiver with VIS detection,
 *                flywheel line sync, and automatic slant correction
 *
 * Strictly VC++ 9.0 (C++98) compatible; zero large stack buffers.
 * Part of WMSSTV (GPLv2).
 */

#include "sstv_rx.h"
#include "../../dsp_hal/cpu_probe.h"

#include <stdlib.h>
#include <string.h>

/* Circular history buffer for demodulated Q8 Hz samples (~1.5s @ 11025 Hz) */
#define RX_HIST_SIZE      32768U
#define RX_HIST_MASK      (RX_HIST_SIZE - 1U)
#define RX_FEED_CHUNK     256
#define RX_MAX_SYNC_WIN   512

typedef enum rx_state_t {
	RX_STATE_VIS_IDLE    = 0,
	RX_STATE_VIS_LEADER1 = 1,
	RX_STATE_VIS_BREAK   = 2,
	RX_STATE_VIS_LEADER2 = 3,
	RX_STATE_VIS_BITS    = 4,
	RX_STATE_FORCE_SYNC  = 5,
	RX_STATE_IMAGE       = 6
} rx_state_t;

struct wmsstv_sstv_rx_t {
	uint32_t                   sample_rate;
	wmsstv_sstv_rx_callbacks_t cb;

	/* Baseband quadrature LPF + CORDIC FM demodulator state */
	wmsstv_fm_demod_state_t    fm_state;
	int32_t                    chunk_freq_q8[RX_FEED_CHUNK];

	/* Circular demodulated frequency history (Q8 Hz) + sync-correlator history */
	int32_t                   *freq_hist;
	int32_t                   *sync_score_hist;
	uint64_t                   total_samples;

	/* Sliding boxcar smoother (~5 ms) for VIS header detection */
	int32_t                    vis_smooth_len;
	int64_t                    vis_smooth_sum;

	/* Sliding sync matched-filter state */
	int32_t                    sync_win_len;
	int64_t                    sync_running_sum;

	/* VIS state machine */
	rx_state_t                 state;
	wmsstv_sstv_mode_id_t      forced_mode;
	const wmsstv_sstv_mode_spec_t *spec;
	uint64_t                   vis_mark_sample;
	int32_t                    vis_leader_count;
	int32_t                    vis_break_count;

	/* Image reception, flywheel sync & automatic slant correction */
	int                        auto_slant_enabled;
	int                        noisy_channel;
	int32_t                    manual_freq_offset_hz;
	int32_t                    manual_slant_ppm;
	int32_t                    estimated_slant_ppm;

	uint16_t                   cur_sync_line;
	uint16_t                   lines_emitted;
	int                        sync_locked;
	uint32_t                   sync_hits;
	uint32_t                   sync_misses;
	int32_t                    last_freq_hz;
	uint32_t                   status_counter;

	/* Line timing in 64-bit Q16 sample coordinates */
	int64_t                    nominal_period_q16;
	int64_t                    est_period_q16;
	int64_t                    cur_sync_end_q16;    /* Sync end for current line being decoded */
	int64_t                    next_sync_pred_q16;  /* Predicted sync end for next line */
	int                        have_cur_sync;
	uint64_t                   decode_ready_sample; /* Sample index when current line is ready */

	/* Online Ordinary Least Squares (OLS) slant regression over (line_k, sync_pos) */
	int                        ols_count;
	int                        ols_base_k;
	int64_t                    ols_base_pos_q16;
	double                     ols_sum_x;
	double                     ols_sum_y;
	double                     ols_sum_xx;
	double                     ols_sum_xy;
	int                        prev_hit_k;
	int64_t                    prev_hit_pos_q16;

	/* Working per-line buffers (heap members, zero stack bloat) */
	uint8_t                    comp_tmp[4][WMSSTV_SSTV_MAX_WIDTH];
	uint8_t                    rgb_row0[WMSSTV_SSTV_MAX_WIDTH * 3];
	uint8_t                    rgb_row1[WMSSTV_SSTV_MAX_WIDTH * 3];
	uint8_t                    r36_even_y[WMSSTV_SSTV_MAX_WIDTH];
	uint8_t                    r36_even_cr[WMSSTV_SSTV_MAX_WIDTH];
	uint8_t                    r36_last_cb[WMSSTV_SSTV_MAX_WIDTH];
	int                        r36_have_even;
	uint16_t                   r36_even_row_idx;
};

static WMSSTV_INLINE uint8_t clamp_u8(int32_t v)
{
	if (v < 0) { return 0U; }
	if (v > 255) { return 255U; }
	return (uint8_t)v;
}

static WMSSTV_INLINE int32_t hist_get_freq_q8(const wmsstv_sstv_rx_t *rx, int64_t sample_idx)
{
	if (sample_idx < 0) {
		return (WMSSTV_FREQ_BLACK << 8);
	}
	return rx->freq_hist[(uint32_t)((uint64_t)sample_idx & RX_HIST_MASK)];
}

static WMSSTV_INLINE int32_t hist_get_sync_score(const wmsstv_sstv_rx_t *rx, int64_t sample_idx)
{
	if (sample_idx < 0) {
		return 0;
	}
	return rx->sync_score_hist[(uint32_t)((uint64_t)sample_idx & RX_HIST_MASK)];
}

/* Symmetric per-sample sync score around 1350 Hz:
 * 1200 Hz sync = +150, >=1500 Hz porch/image = -150 (exact zero bias at pulse edge). */
static WMSSTV_INLINE int32_t freq_q8_to_sync_sample_score(int32_t freq_q8)
{
	int32_t hz = freq_q8 >> 8;
	int32_t s = 1350 - hz;
	if (s >  150) { s =  150; }
	if (s < -150) { s = -150; }
	return s;
}

static WMSSTV_INLINE uint8_t freq_q8_to_pixel(int32_t freq_q8)
{
	/* Map 1500..2300 Hz (Q8: 384000..588800) to 0..255 */
	int32_t rel = freq_q8 - (WMSSTV_FREQ_BLACK << 8);
	int32_t px;
	if (rel <= 0) {
		return 0U;
	}
	/* px = round(rel * 255 / (800 * 256)) = (rel * 255 + 102400) / 204800 */
	px = (int32_t)(((int64_t)rel * 255LL + 102400LL) / 204800LL);
	return clamp_u8(px);
}

static int64_t us_to_samples_q16(uint64_t us, uint32_t sample_rate)
{
	/* samples_q16 = round(us * sample_rate * 65536 / 1000000) */
	uint64_t num = us * (uint64_t)sample_rate;
	/* Avoid overflow: split (num / 1000000) and remainder */
	uint64_t whole = num / 1000000ULL;
	uint64_t rem   = num % 1000000ULL;
	uint64_t frac  = (rem * 65536ULL + 500000ULL) / 1000000ULL;
	return (int64_t)((whole << 16) + frac);
}

static void reset_sync_correlator(wmsstv_sstv_rx_t *rx, uint32_t sync_us)
{
	int32_t win = (int32_t)(((uint64_t)sync_us * (uint64_t)rx->sample_rate + 500000ULL) / 1000000ULL);
	int64_t s;
	int64_t start_s;
	int64_t sum = 0;

	if (win < 8) { win = 8; }
	if (win > RX_MAX_SYNC_WIN) { win = RX_MAX_SYNC_WIN; }
	rx->sync_win_len = win;

	/* Recompute sync_score_hist over available recent history (up to 1.0s) */
	if (rx->total_samples == 0ULL) {
		rx->sync_running_sum = 0;
		return;
	}
	start_s = (int64_t)rx->total_samples - (int64_t)(rx->sample_rate);
	if (start_s < 0) {
		start_s = 0;
	}
	for (s = start_s; s < (int64_t)rx->total_samples; ++s) {
		sum += freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, s));
		if (s - win >= start_s) {
			sum -= freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, s - win));
		}
		rx->sync_score_hist[(uint32_t)((uint64_t)s & RX_HIST_MASK)] = (int32_t)sum;
	}
	rx->sync_running_sum = sum;
}

static void reset_ols(wmsstv_sstv_rx_t *rx)
{
	rx->ols_count        = 0;
	rx->ols_base_k       = 0;
	rx->ols_base_pos_q16 = 0;
	rx->ols_sum_x        = 0.0;
	rx->ols_sum_y        = 0.0;
	rx->ols_sum_xx       = 0.0;
	rx->ols_sum_xy       = 0.0;
	rx->prev_hit_k       = -1000;
	rx->prev_hit_pos_q16 = 0;
}

static void update_ols_and_slant(wmsstv_sstv_rx_t *rx, int line_k, int64_t meas_pos_q16)
{
	if (!rx->auto_slant_enabled) {
		return;
	}

	if (rx->ols_count == 0) {
		rx->ols_base_k       = line_k;
		rx->ols_base_pos_q16 = meas_pos_q16;
		rx->ols_count        = 1;
		rx->ols_sum_x        = 0.0;
		rx->ols_sum_y        = 0.0;
		rx->ols_sum_xx       = 0.0;
		rx->ols_sum_xy       = 0.0;
		rx->prev_hit_k       = line_k;
		rx->prev_hit_pos_q16 = meas_pos_q16;
		return;
	}

	/* Verify incremental rate against nominal period (+/- 2.0% guard against false sync) */
	if (line_k > rx->prev_hit_k) {
		int64_t dk = (int64_t)(line_k - rx->prev_hit_k);
		int64_t inst_period_q16 = (meas_pos_q16 - rx->prev_hit_pos_q16) / dk;
		int64_t min_p = (rx->nominal_period_q16 * 980LL) / 1000LL;
		int64_t max_p = (rx->nominal_period_q16 * 1020LL) / 1000LL;
		if (inst_period_q16 < min_p || inst_period_q16 > max_p) {
			return;
		}
	}

	{
		double x = (double)(line_k - rx->ols_base_k);
		double y = (double)(meas_pos_q16 - rx->ols_base_pos_q16);
		double denom;

		rx->ols_count  += 1;
		rx->ols_sum_x  += x;
		rx->ols_sum_y  += y;
		rx->ols_sum_xx += x * x;
		rx->ols_sum_xy += x * y;
		rx->prev_hit_k       = line_k;
		rx->prev_hit_pos_q16 = meas_pos_q16;

		denom = (double)rx->ols_count * rx->ols_sum_xx - rx->ols_sum_x * rx->ols_sum_x;
		if (rx->ols_count >= 2 && denom > 1e-6) {
			double slope_q16 = ((double)rx->ols_count * rx->ols_sum_xy - rx->ols_sum_x * rx->ols_sum_y) / denom;
			int64_t new_period_q16 = (int64_t)(slope_q16 + 0.5);
			int64_t min_p = (rx->nominal_period_q16 * 985LL) / 1000LL;
			int64_t max_p = (rx->nominal_period_q16 * 1015LL) / 1000LL;
			if (new_period_q16 >= min_p && new_period_q16 <= max_p) {
				double ppm_d;
				rx->est_period_q16 = new_period_q16;
				ppm_d = ((double)(new_period_q16 - rx->nominal_period_q16) * 1000000.0)
				      / (double)rx->nominal_period_q16;
				rx->estimated_slant_ppm = (ppm_d >= 0.0) ? (int32_t)(ppm_d + 0.5) : (int32_t)(ppm_d - 0.5);
			}
		}
	}
}

/* Symmetric equal-width Haar trailing-edge correlator gated by full W_sync pulse energy.
 * Because pre-edge [t - W_edge, t) and post-edge [t, t + W_edge) have identical width,
 * the LPF transition ramp cancels symmetrically and peaks at the exact 0.00-sample edge. */
static int find_sync_peak(
	const wmsstv_sstv_rx_t *rx,
	int64_t                 center_sample,
	int32_t                 radius,
	int64_t                *out_pos_q16)
{
	int32_t w_edge  = 16; /* ~1.45 ms symmetric half-window */
	int64_t s_begin = center_sample - (int64_t)radius;
	int64_t s_end   = center_sample + (int64_t)radius;
	int64_t s;
	int64_t best_s  = center_sample;
	int64_t best_v  = -((int64_t)1 << 60);
	int64_t full_thresh;
	int     found   = 0;

	if (w_edge > rx->sync_win_len) {
		w_edge = rx->sync_win_len;
	}
	if (s_begin < (int64_t)w_edge + 1) {
		s_begin = (int64_t)w_edge + 1;
	}
	if (s_end > (int64_t)rx->total_samples - (int64_t)w_edge - 2) {
		s_end = (int64_t)rx->total_samples - (int64_t)w_edge - 2;
	}
	if (s_begin > s_end) {
		return 0;
	}

	full_thresh = (int64_t)25 * (int64_t)rx->sync_win_len;

	{
		int64_t pre_sum  = 0;
		int64_t post_sum = 0;
		int32_t k;
		for (k = 0; k < w_edge; ++k) {
			pre_sum  += (int64_t)freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, s_begin - w_edge + k));
			post_sum += (int64_t)freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, s_begin + k));
		}

		for (s = s_begin; s <= s_end; ++s) {
			int64_t full_sync = (int64_t)hist_get_sync_score(rx, s - 1);
			if (full_sync >= full_thresh) {
				int64_t v = pre_sum - post_sum;
				if (!found || v > best_v) {
					best_v = v;
					best_s = s;
					found  = 1;
				}
			}
			pre_sum  -= (int64_t)freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, s - w_edge));
			pre_sum  += (int64_t)freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, s));
			post_sum -= (int64_t)freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, s));
			post_sum += (int64_t)freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, s + w_edge));
		}
	}

	if (!found || best_v <= 0) {
		return 0;
	}

	/* Sub-sample parabolic refinement around best_s */
	{
		int64_t v_arr[3];
		int     d;
		int64_t denom, frac_q16 = 0;
		for (d = -1; d <= 1; ++d) {
			int64_t c = best_s + d;
			int64_t pr = 0, po = 0;
			int32_t k;
			for (k = 0; k < w_edge; ++k) {
				pr += (int64_t)freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, c - w_edge + k));
				po += (int64_t)freq_q8_to_sync_sample_score(hist_get_freq_q8(rx, c + k));
			}
			v_arr[d + 1] = pr - po;
		}
		denom = v_arr[0] - 2LL * v_arr[1] + v_arr[2];
		if (denom < 0) {
			frac_q16 = ((v_arr[0] - v_arr[2]) * 32768LL) / denom;
			if (frac_q16 >  32768) { frac_q16 =  32768; }
			if (frac_q16 < -32768) { frac_q16 = -32768; }
		}
		/* Compensate -0.5 sample between diff-midpoint and pixel center */
		*out_pos_q16 = (best_s << 16) + frac_q16 - 32768LL;
	}
	return 1;
}

static int32_t avg_freq_q8_range(const wmsstv_sstv_rx_t *rx, int64_t s0, int64_t s1)
{
	int64_t sum = 0;
	int64_t cnt = 0;
	int64_t s;
	if (s0 < 0) { s0 = 0; }
	if (s1 > (int64_t)rx->total_samples) { s1 = (int64_t)rx->total_samples; }
	for (s = s0; s < s1; ++s) {
		sum += (int64_t)hist_get_freq_q8(rx, s);
		cnt += 1;
	}
	if (cnt <= 0) {
		return (WMSSTV_FREQ_BLACK << 8);
	}
	return (int32_t)(sum / cnt);
}

/* Scale a nominal microsecond offset by the active slant-corrected line period. */
static int64_t scale_us_to_q16(const wmsstv_sstv_rx_t *rx, int64_t us)
{
	/* offset_q16 = us * est_period_q16 / line_period_us */
	return (us * rx->est_period_q16) / (int64_t)rx->spec->line_period_us;
}

static WMSSTV_INLINE int32_t sample_freq_interp_q8(const wmsstv_sstv_rx_t *rx, int64_t pos_q16, int64_t max_idx)
{
	int64_t s0   = pos_q16 >> 16;
	int32_t frac = (int32_t)(pos_q16 & 0xFFFFLL);
	int32_t f0, f1;
	if (s0 < 0) { s0 = 0; frac = 0; }
	if (s0 >= max_idx) { s0 = max_idx; frac = 0; }
	f0 = hist_get_freq_q8(rx, s0);
	f1 = hist_get_freq_q8(rx, (s0 < max_idx) ? (s0 + 1) : s0);
	return f0 + (int32_t)(((int64_t)(f1 - f0) * (int64_t)frac) >> 16);
}

static WMSSTV_INLINE int32_t clamp_pixel_freq_q8(int32_t fq8)
{
	/* Clamp FM click noise spikes before pixel averaging (zero effect on clean pixels). */
	const int32_t lo = 1460 << 8;
	const int32_t hi = 2340 << 8;
	if (fq8 < lo) { return lo; }
	if (fq8 > hi) { return hi; }
	return fq8;
}

/* Sample `width` pixels from [start_q16, start_q16 + dur_q16) with zero-bias symmetric interpolation. */
static void sample_component_row(
	const wmsstv_sstv_rx_t *rx,
	int64_t                 start_q16,
	int64_t                 dur_q16,
	uint16_t                width,
	uint8_t                *out_buf)
{
	uint16_t x;
	int64_t  px_step_q16 = dur_q16 / (int64_t)width;
	int64_t  max_idx = (int64_t)rx->total_samples - 1;

	for (x = 0; x < width; ++x) {
		int64_t center_q16 = start_q16 + ((dur_q16 * (int64_t)(2U * x + 1U)) / (int64_t)(2U * width));
		int32_t fq8;

		if (px_step_q16 < (3LL << 16)) {
			/* Narrow pixel (Martin M2 / PD120 / R36 chroma): 1:2:1 over +/-25% pixel width */
			int64_t d  = px_step_q16 >> 2;
			int32_t fl = clamp_pixel_freq_q8(sample_freq_interp_q8(rx, center_q16 - d, max_idx));
			int32_t fc = clamp_pixel_freq_q8(sample_freq_interp_q8(rx, center_q16,     max_idx));
			int32_t fr = clamp_pixel_freq_q8(sample_freq_interp_q8(rx, center_q16 + d, max_idx));
			fq8 = (fl + (fc << 1) + fr + 2) >> 2;
		} else {
			/* Wide pixel (>=3 samples/px): 5-tap symmetric average over +/-32% pixel width */
			int64_t d1 = px_step_q16 / 6LL;
			int64_t d2 = px_step_q16 / 3LL;
			int32_t f0 = clamp_pixel_freq_q8(sample_freq_interp_q8(rx, center_q16 - d2, max_idx));
			int32_t f1 = clamp_pixel_freq_q8(sample_freq_interp_q8(rx, center_q16 - d1, max_idx));
			int32_t f2 = clamp_pixel_freq_q8(sample_freq_interp_q8(rx, center_q16,      max_idx));
			int32_t f3 = clamp_pixel_freq_q8(sample_freq_interp_q8(rx, center_q16 + d1, max_idx));
			int32_t f4 = clamp_pixel_freq_q8(sample_freq_interp_q8(rx, center_q16 + d2, max_idx));
			fq8 = (f0 + (f1 << 1) + (f2 << 1) + (f3 << 1) + f4 + 4) >> 3;
		}
		out_buf[x] = freq_q8_to_pixel(fq8);
	}
}

static void smooth_row_121(uint8_t *buf, uint16_t width)
{
	uint16_t x;
	uint8_t  prev;
	if (width < 3U) { return; }
	prev = buf[0];
	for (x = 1U; x + 1U < width; ++x) {
		uint8_t cur = buf[x];
		buf[x] = (uint8_t)(((uint32_t)prev + ((uint32_t)cur << 1) + (uint32_t)buf[x + 1U] + 2U) >> 2);
		prev = cur;
	}
}

static void smooth_chroma_5tap(uint8_t *buf, uint16_t width)
{
	uint16_t x;
	uint8_t  p2, p1;
	if (width < 5U) { return; }
	p2 = buf[0];
	p1 = buf[1];
	for (x = 2U; x + 2U < width; ++x) {
		uint8_t cur = buf[x];
		uint32_t v = (uint32_t)p2 + ((uint32_t)p1 << 1) + ((uint32_t)cur << 1)
		           + ((uint32_t)buf[x + 1U] << 1) + (uint32_t)buf[x + 2U];
		buf[x] = (uint8_t)((v + 4U) >> 3);
		p2 = p1;
		p1 = cur;
	}
}

static void emit_rgb_row(wmsstv_sstv_rx_t *rx, uint16_t y, const uint8_t *rgb)
{
	if (y >= rx->spec->height) {
		return;
	}
	if (rx->cb.on_scanline_ready != NULL) {
		rx->cb.on_scanline_ready(rx->cb.user_data, y, rgb, rx->spec->width);
	}
	rx->lines_emitted = (uint16_t)(y + 1U);
}

static void decode_and_emit_line(wmsstv_sstv_rx_t *rx, uint16_t sync_line, int64_t sync_end_q16)
{
	const wmsstv_sstv_mode_spec_t *sp = rx->spec;
	uint8_t *c0 = rx->comp_tmp[0];
	uint8_t *c1 = rx->comp_tmp[1];
	uint8_t *c2 = rx->comp_tmp[2];
	uint8_t *c3 = rx->comp_tmp[3];
	uint16_t x;
	int64_t  t_base = sync_end_q16;

	if (sp->family == WMSSTV_FAMILY_MARTIN) {
		int64_t g0 = t_base + scale_us_to_q16(rx, (int64_t)sp->porch_us);
		int64_t b0 = g0 + scale_us_to_q16(rx, (int64_t)sp->scan_y_us + (int64_t)sp->sep_us);
		int64_t r0 = b0 + scale_us_to_q16(rx, (int64_t)sp->scan_y_us + (int64_t)sp->sep_us);
		int64_t d  = scale_us_to_q16(rx, (int64_t)sp->scan_y_us);
		sample_component_row(rx, g0, d, sp->width, c0); /* G */
		sample_component_row(rx, b0, d, sp->width, c1); /* B */
		sample_component_row(rx, r0, d, sp->width, c2); /* R */
		if (rx->noisy_channel) {
			smooth_row_121(c0, sp->width);
			smooth_row_121(c1, sp->width);
			smooth_row_121(c2, sp->width);
		}
		for (x = 0; x < sp->width; ++x) {
			rx->rgb_row0[x * 3U + 0U] = c2[x];
			rx->rgb_row0[x * 3U + 1U] = c0[x];
			rx->rgb_row0[x * 3U + 2U] = c1[x];
		}
		emit_rgb_row(rx, sync_line, rx->rgb_row0);
	} else if (sp->family == WMSSTV_FAMILY_SCOTTIE) {
		/* sync_end_q16 is end of mid-line sync (between B and R of `sync_line`) */
		int64_t d  = scale_us_to_q16(rx, (int64_t)sp->scan_y_us);
		int64_t b0 = t_base - scale_us_to_q16(rx, (int64_t)sp->sync_us + (int64_t)sp->scan_y_us);
		int64_t g0 = b0 - scale_us_to_q16(rx, (int64_t)sp->sep_us + (int64_t)sp->scan_y_us);
		int64_t r0 = t_base + scale_us_to_q16(rx, (int64_t)sp->porch_us);
		sample_component_row(rx, g0, d, sp->width, c0); /* G */
		sample_component_row(rx, b0, d, sp->width, c1); /* B */
		sample_component_row(rx, r0, d, sp->width, c2); /* R */
		if (rx->noisy_channel) {
			smooth_row_121(c0, sp->width);
			smooth_row_121(c1, sp->width);
			smooth_row_121(c2, sp->width);
		}
		for (x = 0; x < sp->width; ++x) {
			rx->rgb_row0[x * 3U + 0U] = c2[x];
			rx->rgb_row0[x * 3U + 1U] = c0[x];
			rx->rgb_row0[x * 3U + 2U] = c1[x];
		}
		emit_rgb_row(rx, sync_line, rx->rgb_row0);
	} else if (sp->family == WMSSTV_FAMILY_ROBOT36) {
		int64_t y0   = t_base + scale_us_to_q16(rx, (int64_t)sp->porch_us);
		int64_t dy   = scale_us_to_q16(rx, (int64_t)sp->scan_y_us);
		int64_t sep0 = y0 + dy;
		int64_t dsep = scale_us_to_q16(rx, (int64_t)sp->sep_us);
		int64_t ch0  = sep0 + dsep + scale_us_to_q16(rx, (int64_t)sp->sep_porch_us);
		int64_t dch  = scale_us_to_q16(rx, (int64_t)sp->scan_c_us);
		int32_t sep_hz = avg_freq_q8_range(rx, (sep0 + (dsep >> 2)) >> 16, (sep0 + (dsep * 3LL) / 4LL) >> 16) >> 8;
		int     is_even = ((sync_line & 1U) == 0U) ? 1 : 0;
		/* Honor clear separator tone (1500=even/Cr, 2300=odd/Cb) when unambiguous */
		if (sep_hz < 1700) { is_even = 1; }
		else if (sep_hz > 2100) { is_even = 0; }

		sample_component_row(rx, y0,  dy,  sp->width, c0);
		sample_component_row(rx, ch0, dch, sp->width, c1);
		if (rx->noisy_channel) {
			smooth_row_121(c0, sp->width);
			smooth_chroma_5tap(c1, sp->width);
		}
		if (is_even) {
			memcpy(rx->r36_even_y,  c0, sp->width);
			memcpy(rx->r36_even_cr, c1, sp->width);
			rx->r36_have_even    = 1;
			rx->r36_even_row_idx = sync_line;
		} else {
			memcpy(rx->r36_last_cb, c1, sp->width);
			if (rx->r36_have_even) {
				for (x = 0; x < sp->width; ++x) {
					wmsstv_ycbcr_to_rgb(rx->r36_even_y[x], rx->r36_even_cr[x], c1[x],
						&rx->rgb_row0[x * 3U + 0U], &rx->rgb_row0[x * 3U + 1U], &rx->rgb_row0[x * 3U + 2U]);
				}
				emit_rgb_row(rx, rx->r36_even_row_idx, rx->rgb_row0);
				rx->r36_have_even = 0;
			}
			for (x = 0; x < sp->width; ++x) {
				wmsstv_ycbcr_to_rgb(c0[x], rx->r36_even_cr[x], c1[x],
					&rx->rgb_row1[x * 3U + 0U], &rx->rgb_row1[x * 3U + 1U], &rx->rgb_row1[x * 3U + 2U]);
			}
			emit_rgb_row(rx, sync_line, rx->rgb_row1);
		}
	} else if (sp->family == WMSSTV_FAMILY_ROBOT72) {
		int64_t y0  = t_base + scale_us_to_q16(rx, (int64_t)sp->porch_us);
		int64_t dy  = scale_us_to_q16(rx, (int64_t)sp->scan_y_us);
		int64_t cr0 = y0 + dy + scale_us_to_q16(rx, (int64_t)sp->sep_us + (int64_t)sp->sep_porch_us);
		int64_t dc  = scale_us_to_q16(rx, (int64_t)sp->scan_c_us);
		int64_t cb0 = cr0 + dc + scale_us_to_q16(rx, (int64_t)sp->sep_us + (int64_t)sp->sep_porch_us);
		sample_component_row(rx, y0,  dy, sp->width, c0);
		sample_component_row(rx, cr0, dc, sp->width, c1);
		sample_component_row(rx, cb0, dc, sp->width, c2);
		if (rx->noisy_channel) {
			smooth_row_121(c0, sp->width);
			smooth_chroma_5tap(c1, sp->width);
			smooth_chroma_5tap(c2, sp->width);
		}
		for (x = 0; x < sp->width; ++x) {
			wmsstv_ycbcr_to_rgb(c0[x], c1[x], c2[x],
				&rx->rgb_row0[x * 3U + 0U], &rx->rgb_row0[x * 3U + 1U], &rx->rgb_row0[x * 3U + 2U]);
		}
		emit_rgb_row(rx, sync_line, rx->rgb_row0);
	} else if (sp->family == WMSSTV_FAMILY_PD) {
		int64_t d   = scale_us_to_q16(rx, (int64_t)sp->scan_y_us);
		int64_t y0  = t_base + scale_us_to_q16(rx, (int64_t)sp->porch_us);
		int64_t cr0 = y0 + d;
		int64_t cb0 = cr0 + d;
		int64_t y1  = cb0 + d;
		uint16_t row0 = (uint16_t)(sync_line * 2U);
		sample_component_row(rx, y0,  d, sp->width, c0);
		sample_component_row(rx, cr0, d, sp->width, c1);
		sample_component_row(rx, cb0, d, sp->width, c2);
		sample_component_row(rx, y1,  d, sp->width, c3);
		if (rx->noisy_channel) {
			smooth_row_121(c0, sp->width);
			smooth_chroma_5tap(c1, sp->width);
			smooth_chroma_5tap(c2, sp->width);
			smooth_row_121(c3, sp->width);
		}
		for (x = 0; x < sp->width; ++x) {
			wmsstv_ycbcr_to_rgb(c0[x], c1[x], c2[x],
				&rx->rgb_row0[x * 3U + 0U], &rx->rgb_row0[x * 3U + 1U], &rx->rgb_row0[x * 3U + 2U]);
			wmsstv_ycbcr_to_rgb(c3[x], c1[x], c2[x],
				&rx->rgb_row1[x * 3U + 0U], &rx->rgb_row1[x * 3U + 1U], &rx->rgb_row1[x * 3U + 2U]);
		}
		emit_rgb_row(rx, row0, rx->rgb_row0);
		emit_rgb_row(rx, (uint16_t)(row0 + 1U), rx->rgb_row1);
	}
}

static int32_t compute_sync_search_radius(const wmsstv_sstv_rx_t *rx)
{
	int32_t by_period = (int32_t)(((rx->nominal_period_q16 >> 16) * 18LL) / 1000LL); /* +/- 1.8% */
	int32_t min_rad   = rx->sync_win_len;
	int32_t r = (by_period > min_rad) ? by_period : min_rad;
	if (r < 24)  { r = 24; }
	if (r > 320) { r = 320; }
	return r;
}

static void start_image_reception(wmsstv_sstv_rx_t *rx, const wmsstv_sstv_mode_spec_t *sp, uint64_t t_vis_end)
{
	int64_t nom_p = us_to_samples_q16(sp->line_period_us, rx->sample_rate);
	int64_t man_p = (nom_p * (1000000LL + (int64_t)rx->manual_slant_ppm)) / 1000000LL;

	rx->spec               = sp;
	rx->state              = RX_STATE_IMAGE;
	rx->cur_sync_line      = 0U;
	rx->lines_emitted      = 0U;
	rx->sync_locked        = 0;
	rx->sync_hits          = 0U;
	rx->sync_misses        = 0U;
	rx->estimated_slant_ppm = rx->manual_slant_ppm;
	rx->nominal_period_q16 = nom_p;
	rx->est_period_q16     = man_p;
	rx->have_cur_sync      = 0;
	rx->r36_have_even      = 0;
	memset(rx->r36_even_cr, 128, sizeof(rx->r36_even_cr));
	memset(rx->r36_last_cb, 128, sizeof(rx->r36_last_cb));

	reset_sync_correlator(rx, sp->sync_us);
	reset_ols(rx);

	if (sp->family == WMSSTV_FAMILY_SCOTTIE) {
		/* First periodic mid-line sync ends after StartSync + Sep + G + Sep + B + Sync */
		uint64_t first_sync_us = (uint64_t)sp->sync_us * 2ULL
		                       + (uint64_t)sp->sep_us * 2ULL
		                       + (uint64_t)sp->scan_y_us * 2ULL;
		rx->next_sync_pred_q16 = ((int64_t)t_vis_end << 16) + us_to_samples_q16(first_sync_us, rx->sample_rate);
	} else {
		/* Line 0 sync ends `sync_us` after VIS stop bit */
		rx->next_sync_pred_q16 = ((int64_t)t_vis_end << 16) + us_to_samples_q16(sp->sync_us, rx->sample_rate);
	}
}

static void finish_image(wmsstv_sstv_rx_t *rx)
{
	wmsstv_sstv_mode_id_t done_mode = rx->spec->id;
	uint16_t w = rx->spec->width;
	uint16_t h = rx->spec->height;

	/* Flush any pending Robot 36 even row */
	if (rx->spec->family == WMSSTV_FAMILY_ROBOT36 && rx->r36_have_even) {
		uint16_t x;
		for (x = 0; x < w; ++x) {
			wmsstv_ycbcr_to_rgb(rx->r36_even_y[x], rx->r36_even_cr[x], rx->r36_last_cb[x],
				&rx->rgb_row0[x * 3U + 0U], &rx->rgb_row0[x * 3U + 1U], &rx->rgb_row0[x * 3U + 2U]);
		}
		emit_rgb_row(rx, rx->r36_even_row_idx, rx->rgb_row0);
		rx->r36_have_even = 0;
	}

	if (rx->cb.on_image_complete != NULL) {
		rx->cb.on_image_complete(rx->cb.user_data, done_mode, w, h);
	}

	if (rx->forced_mode != WMSSTV_MODE_UNKNOWN) {
		rx->state = RX_STATE_FORCE_SYNC;
	} else {
		rx->state = RX_STATE_VIS_IDLE;
		rx->spec  = NULL;
	}
	rx->sync_locked      = 0;
	rx->vis_leader_count = 0;
	rx->vis_break_count  = 0;
}

static void process_vis_sample(wmsstv_sstv_rx_t *rx, int32_t smooth_hz)
{
	int32_t min_l1  = (int32_t)((rx->sample_rate * 100U) / 1000U); /* 100 ms */
	int32_t min_l2  = (int32_t)((rx->sample_rate * 140U) / 1000U); /* 140 ms */
	int32_t min_brk = (int32_t)((rx->sample_rate *   3U) / 1000U); /*   3 ms */
	int32_t max_brk = (int32_t)((rx->sample_rate *  28U) / 1000U); /*  28 ms */

	switch (rx->state) {
	case RX_STATE_VIS_IDLE:
		if (smooth_hz >= 1780 && smooth_hz <= 2020) {
			rx->vis_leader_count += 1;
			if (rx->vis_leader_count >= min_l1) {
				rx->state = RX_STATE_VIS_LEADER1;
			}
		} else {
			rx->vis_leader_count = 0;
		}
		break;

	case RX_STATE_VIS_LEADER1:
		if (smooth_hz >= 1760 && smooth_hz <= 2040) {
			rx->vis_leader_count += 1;
		} else if (smooth_hz < 1550) {
			rx->vis_break_count = 1;
			rx->state = RX_STATE_VIS_BREAK;
		} else if (smooth_hz > 2040) {
			rx->vis_leader_count = 0;
			rx->state = RX_STATE_VIS_IDLE;
		}
		/* Allow smooth transition through [1550, 1760) without resetting */
		break;

	case RX_STATE_VIS_BREAK:
		if (smooth_hz < 1760) {
			rx->vis_break_count += 1;
			if (rx->vis_break_count > max_brk) {
				rx->vis_leader_count = 0;
				rx->state = RX_STATE_VIS_IDLE;
			}
		} else if (smooth_hz <= 2040 && rx->vis_break_count >= min_brk) {
			rx->vis_leader_count = 1;
			rx->state = RX_STATE_VIS_LEADER2;
		} else {
			rx->vis_leader_count = 0;
			rx->state = RX_STATE_VIS_IDLE;
		}
		break;

	case RX_STATE_VIS_LEADER2:
		if (smooth_hz >= 1760 && smooth_hz <= 2040) {
			rx->vis_leader_count += 1;
		} else if (smooth_hz < 1550) {
			if (rx->vis_leader_count >= min_l2) {
				/* Adjust mark back by half smoothing window for exact transition edge */
				uint64_t half_s = (uint64_t)(rx->vis_smooth_len >> 1);
				rx->vis_mark_sample = (rx->total_samples > half_s) ? (rx->total_samples - half_s) : 0ULL;
				rx->state = RX_STATE_VIS_BITS;
			} else {
				rx->vis_leader_count = 0;
				rx->state = RX_STATE_VIS_IDLE;
			}
		} else if (smooth_hz > 2040) {
			rx->vis_leader_count = 0;
			rx->state = RX_STATE_VIS_IDLE;
		}
		break;

	case RX_STATE_VIS_BITS:
		{
			uint64_t vis_len = (uint64_t)(((uint64_t)rx->sample_rate * 305ULL) / 1000ULL);
			if (rx->total_samples >= rx->vis_mark_sample + vis_len) {
				int     b;
				int32_t bit_hz[10];
				int32_t ref_1200;
				uint8_t vis_8bit = 0U;
				uint8_t vis_7bit;
				uint8_t parity_bit;
				const wmsstv_sstv_mode_spec_t *sp;

				for (b = 0; b < 10; ++b) {
					int64_t s0 = (int64_t)rx->vis_mark_sample + (int64_t)(((uint64_t)rx->sample_rate * (uint64_t)(b * 30 + 6)) / 1000ULL);
					int64_t s1 = (int64_t)rx->vis_mark_sample + (int64_t)(((uint64_t)rx->sample_rate * (uint64_t)(b * 30 + 24)) / 1000ULL);
					bit_hz[b] = avg_freq_q8_range(rx, s0, s1) >> 8;
				}
				/* Self-referencing 1200 Hz midpoint cancels +/-25 Hz SSB offset */
				ref_1200 = (bit_hz[0] + bit_hz[9]) >> 1;
				for (b = 0; b < 8; ++b) {
					if (bit_hz[b + 1] < ref_1200) {
						vis_8bit |= (uint8_t)(1U << b);
					}
				}
				vis_7bit   = (uint8_t)(vis_8bit & 0x7FU);
				parity_bit = (uint8_t)((vis_8bit >> 7) & 1U);
				sp = wmsstv_sstv_find_mode_by_vis(vis_7bit);

				if (sp != NULL &&
				    parity_bit == wmsstv_sstv_vis_even_parity(vis_7bit) &&
				    ref_1200 >= 1060 && ref_1200 <= 1360) {
					uint64_t t_end = rx->vis_mark_sample + (uint64_t)(((uint64_t)rx->sample_rate * 300ULL + 500ULL) / 1000ULL);
					/* Blind SNR estimate from 180 ms of Leader 2 frequency jitter */
					int64_t l2_s0 = (int64_t)rx->vis_mark_sample - (int64_t)(((uint64_t)rx->sample_rate * 220ULL) / 1000ULL);
					int64_t l2_s1 = (int64_t)rx->vis_mark_sample - (int64_t)(((uint64_t)rx->sample_rate *  40ULL) / 1000ULL);
					int32_t l2_mean = avg_freq_q8_range(rx, l2_s0, l2_s1);
					int64_t mad_sum = 0;
					int64_t mad_cnt = 0;
					int64_t s;
					for (s = l2_s0; s < l2_s1; ++s) {
						int32_t d = hist_get_freq_q8(rx, s) - l2_mean;
						mad_sum += (d < 0) ? -d : d;
						mad_cnt += 1;
					}
					if (mad_cnt > 0 && ((mad_sum / mad_cnt) >> 8) > 25) {
						/* Noisy channel: switch LPF taps in-place to 950 Hz (phase-continuous) */
						wmsstv_fm_demod_state_t tmp;
						wmsstv_fm_demod_state_init(&tmp, rx->sample_rate, WMSSTV_FREQ_CENTER, 950);
						memcpy(rx->fm_state.taps_q15, tmp.taps_q15, sizeof(tmp.taps_q15));
						rx->noisy_channel = 1;
					} else {
						rx->noisy_channel = 0;
					}
					if (rx->cb.on_vis_detected != NULL) {
						rx->cb.on_vis_detected(rx->cb.user_data, sp->id, vis_7bit);
					}
					start_image_reception(rx, sp, t_end);
				} else {
					rx->vis_leader_count = 0;
					rx->state = RX_STATE_VIS_IDLE;
				}
			}
		}
		break;

	default:
		break;
	}
}

static void process_image_sample(wmsstv_sstv_rx_t *rx)
{
	const wmsstv_sstv_mode_spec_t *sp = rx->spec;
	int32_t radius = compute_sync_search_radius(rx);
	int64_t next_pred_sample;

	if (!rx->have_cur_sync) {
		/* Lock onto Line 0 sync pulse (or Scottie first mid-line sync) */
		int64_t pred_s = rx->next_sync_pred_q16 >> 16;
		if ((int64_t)rx->total_samples >= pred_s + (int64_t)radius + 20) {
			int64_t meas_q16 = rx->next_sync_pred_q16;
			if (find_sync_peak(rx, pred_s, radius, &meas_q16)) {
				rx->cur_sync_end_q16 = meas_q16;
				rx->sync_locked      = 1;
				rx->sync_hits       += 1U;
				update_ols_and_slant(rx, 0, meas_q16);
			} else {
				rx->cur_sync_end_q16 = rx->next_sync_pred_q16;
				rx->sync_locked      = 0;
				rx->sync_misses     += 1U;
			}
			rx->have_cur_sync      = 1;
			rx->next_sync_pred_q16 = rx->cur_sync_end_q16 + rx->est_period_q16;
		}
		return;
	}

	/* Last scanline has no trailing sync pulse: wait until its pixels finish */
	if (rx->cur_sync_line + 1U >= sp->sync_lines) {
		int64_t tail_us = (sp->family == WMSSTV_FAMILY_SCOTTIE)
		                ? (int64_t)(sp->porch_us + sp->scan_y_us)
		                : (int64_t)(sp->line_period_us - sp->sync_us);
		int64_t end_s = (rx->cur_sync_end_q16 + scale_us_to_q16(rx, tail_us) + 65535LL) >> 16;
		if ((int64_t)rx->total_samples >= end_s + 2) {
			decode_and_emit_line(rx, rx->cur_sync_line, rx->cur_sync_end_q16);
			finish_image(rx);
		}
		return;
	}

	/* Normal line k: wait for Sync #(k+1) window, update OLS slant, then decode line k */
	next_pred_sample = rx->next_sync_pred_q16 >> 16;
	if ((int64_t)rx->total_samples >= next_pred_sample + (int64_t)radius + 20) {
		int64_t meas_q16 = rx->next_sync_pred_q16;
		int     hit = find_sync_peak(rx, next_pred_sample, radius, &meas_q16);
		int64_t next_line_sync_q16;

		if (hit) {
			rx->sync_locked  = 1;
			rx->sync_hits   += 1U;
			update_ols_and_slant(rx, (int)(rx->cur_sync_line + 1U), meas_q16);
			/* After OLS converges (>=4 hits), blend measured sync with OLS line
			 * to eliminate +/-1..2 sample AWGN horizontal jitter while tracking phase */
			if (rx->ols_count >= 4) {
				double x_next = (double)((int)(rx->cur_sync_line + 1U) - rx->ols_base_k);
				double mean_x = rx->ols_sum_x / (double)rx->ols_count;
				double mean_y = rx->ols_sum_y / (double)rx->ols_count;
				double ols_y  = mean_y + (double)rx->est_period_q16 * (x_next - mean_x);
				int64_t ols_pos_q16 = rx->ols_base_pos_q16 + (int64_t)(ols_y + 0.5);
				/* 75% OLS regression line + 25% direct measurement */
				next_line_sync_q16 = (ols_pos_q16 * 3LL + meas_q16) >> 2;
			} else {
				next_line_sync_q16 = meas_q16;
			}
		} else {
			/* Flywheel on missed sync pulse */
			rx->sync_locked  = 0;
			rx->sync_misses += 1U;
			next_line_sync_q16 = rx->next_sync_pred_q16;
		}

		decode_and_emit_line(rx, rx->cur_sync_line, rx->cur_sync_end_q16);

		rx->cur_sync_line     += 1U;
		rx->cur_sync_end_q16   = next_line_sync_q16;
		rx->next_sync_pred_q16 = next_line_sync_q16 + rx->est_period_q16;
	}
}

static void process_force_sync_sample(wmsstv_sstv_rx_t *rx)
{
	const wmsstv_sstv_mode_spec_t *sp = rx->spec;
	int32_t score = hist_get_sync_score(rx, (int64_t)rx->total_samples - 2);
	int32_t prev  = hist_get_sync_score(rx, (int64_t)rx->total_samples - 3);
	int32_t next  = hist_get_sync_score(rx, (int64_t)rx->total_samples - 1);
	int32_t thresh = 55 * rx->sync_win_len;

	if (sp == NULL || rx->total_samples < (uint64_t)(rx->sync_win_len + 4)) {
		return;
	}
	if (score >= thresh && score >= prev && score > next) {
		int64_t pos_q16 = ((int64_t)(rx->total_samples - 2)) << 16;
		rx->state              = RX_STATE_IMAGE;
		rx->cur_sync_line      = 0U;
		rx->lines_emitted      = 0U;
		rx->sync_locked        = 1;
		rx->sync_hits          = 1U;
		rx->sync_misses        = 0U;
		rx->have_cur_sync      = 1;
		rx->cur_sync_end_q16   = pos_q16;
		rx->next_sync_pred_q16 = pos_q16 + rx->est_period_q16;
		reset_ols(rx);
		update_ols_and_slant(rx, 0, pos_q16);
	}
}

static void push_demod_sample(wmsstv_sstv_rx_t *rx, int32_t raw_freq_q8)
{
	int32_t  adj_q8 = raw_freq_q8 - (rx->manual_freq_offset_hz << 8);
	uint64_t idx    = rx->total_samples;
	uint32_t slot   = (uint32_t)(idx & RX_HIST_MASK);
	int32_t  smooth_hz;

	rx->freq_hist[slot] = adj_q8;

	/* Update VIS smoothing boxcar */
	rx->vis_smooth_sum += (int64_t)adj_q8;
	if (idx >= (uint64_t)rx->vis_smooth_len) {
		rx->vis_smooth_sum -= (int64_t)hist_get_freq_q8(rx, (int64_t)idx - (int64_t)rx->vis_smooth_len);
	}
	smooth_hz = (int32_t)((rx->vis_smooth_sum / (int64_t)rx->vis_smooth_len) >> 8);
	rx->last_freq_hz = smooth_hz;

	/* Update sliding sync matched-filter sum when active */
	if (rx->sync_win_len > 0) {
		rx->sync_running_sum += (int64_t)freq_q8_to_sync_sample_score(adj_q8);
		if (idx >= (uint64_t)rx->sync_win_len) {
			rx->sync_running_sum -= (int64_t)freq_q8_to_sync_sample_score(
				hist_get_freq_q8(rx, (int64_t)idx - (int64_t)rx->sync_win_len));
		}
		rx->sync_score_hist[slot] = (int32_t)rx->sync_running_sum;
	}

	rx->total_samples = idx + 1ULL;

	if (rx->state == RX_STATE_IMAGE) {
		process_image_sample(rx);
	} else if (rx->state == RX_STATE_FORCE_SYNC) {
		process_force_sync_sample(rx);
	} else {
		process_vis_sample(rx, smooth_hz);
	}

	rx->status_counter += 1U;
	if (rx->status_counter >= (rx->sample_rate / 10U)) {
		rx->status_counter = 0U;
		if (rx->cb.on_status_update != NULL) {
			rx->cb.on_status_update(rx->cb.user_data, rx->last_freq_hz,
				rx->sync_locked, rx->estimated_slant_ppm);
		}
	}
}

extern "C" wmsstv_sstv_rx_t *wmsstv_sstv_rx_create(
	uint32_t                          sample_rate,
	const wmsstv_sstv_rx_callbacks_t *callbacks)
{
	wmsstv_sstv_rx_t *rx = NULL;
	if (sample_rate < 8000U || sample_rate > 48000U) {
		return NULL;
	}
	rx = (wmsstv_sstv_rx_t *)calloc(1, sizeof(wmsstv_sstv_rx_t));
	if (rx == NULL) {
		return NULL;
	}
	rx->freq_hist       = (int32_t *)calloc(RX_HIST_SIZE, sizeof(int32_t));
	rx->sync_score_hist = (int32_t *)calloc(RX_HIST_SIZE, sizeof(int32_t));
	if (rx->freq_hist == NULL || rx->sync_score_hist == NULL) {
		wmsstv_sstv_rx_destroy(rx);
		return NULL;
	}

	rx->sample_rate        = sample_rate;
	rx->auto_slant_enabled = 1;
	rx->forced_mode        = WMSSTV_MODE_UNKNOWN;
	rx->vis_smooth_len     = (int32_t)((sample_rate * 5U + 500U) / 1000U); /* ~5 ms */
	if (rx->vis_smooth_len < 8) { rx->vis_smooth_len = 8; }
	if (callbacks != NULL) {
		rx->cb = *callbacks;
	}

	wmsstv_dsp_init();
	/* Wideband default (1950 Hz, 23-tap Hamming); narrows to 950 Hz automatically on noisy channels */
	wmsstv_fm_demod_state_init(&rx->fm_state, sample_rate, WMSSTV_FREQ_CENTER, 1950);
	wmsstv_sstv_rx_reset(rx);
	return rx;
}

extern "C" void wmsstv_sstv_rx_destroy(wmsstv_sstv_rx_t *rx)
{
	if (rx == NULL) {
		return;
	}
	if (rx->freq_hist != NULL) { free(rx->freq_hist); }
	if (rx->sync_score_hist != NULL) { free(rx->sync_score_hist); }
	free(rx);
}

extern "C" void wmsstv_sstv_rx_reset(wmsstv_sstv_rx_t *rx)
{
	if (rx == NULL) {
		return;
	}
	wmsstv_fm_demod_state_init(&rx->fm_state, rx->sample_rate, WMSSTV_FREQ_CENTER, 1950);
	rx->noisy_channel = 0;
	memset(rx->freq_hist, 0, RX_HIST_SIZE * sizeof(int32_t));
	memset(rx->sync_score_hist, 0, RX_HIST_SIZE * sizeof(int32_t));
	rx->total_samples       = 0ULL;
	rx->vis_smooth_sum      = 0;
	rx->sync_running_sum    = 0;
	rx->sync_win_len        = 0;
	rx->vis_leader_count    = 0;
	rx->vis_break_count     = 0;
	rx->cur_sync_line       = 0U;
	rx->lines_emitted       = 0U;
	rx->sync_locked         = 0;
	rx->sync_hits           = 0U;
	rx->sync_misses         = 0U;
	rx->have_cur_sync       = 0;
	rx->r36_have_even       = 0;
	rx->estimated_slant_ppm = rx->manual_slant_ppm;
	reset_ols(rx);

	if (rx->forced_mode != WMSSTV_MODE_UNKNOWN) {
		const wmsstv_sstv_mode_spec_t *sp = wmsstv_sstv_get_mode_spec(rx->forced_mode);
		if (sp != NULL) {
			int64_t nom_p = us_to_samples_q16(sp->line_period_us, rx->sample_rate);
			rx->spec               = sp;
			rx->state              = RX_STATE_FORCE_SYNC;
			rx->nominal_period_q16 = nom_p;
			rx->est_period_q16     = (nom_p * (1000000LL + (int64_t)rx->manual_slant_ppm)) / 1000000LL;
			reset_sync_correlator(rx, sp->sync_us);
			return;
		}
	}
	rx->spec  = NULL;
	rx->state = RX_STATE_VIS_IDLE;
}

extern "C" int wmsstv_sstv_rx_force_mode(wmsstv_sstv_rx_t *rx, wmsstv_sstv_mode_id_t mode)
{
	if (rx == NULL) {
		return 0;
	}
	if (mode != WMSSTV_MODE_UNKNOWN && wmsstv_sstv_get_mode_spec(mode) == NULL) {
		return 0;
	}
	rx->forced_mode = mode;
	wmsstv_sstv_rx_reset(rx);
	return 1;
}

extern "C" void wmsstv_sstv_rx_set_adjustments(wmsstv_sstv_rx_t *rx, int32_t freq_offset_hz, int32_t slant_ppm)
{
	if (rx == NULL) {
		return;
	}
	rx->manual_freq_offset_hz = freq_offset_hz;
	rx->manual_slant_ppm      = slant_ppm;
	if (!rx->auto_slant_enabled && rx->spec != NULL) {
		rx->est_period_q16 = (rx->nominal_period_q16 * (1000000LL + (int64_t)slant_ppm)) / 1000000LL;
		rx->estimated_slant_ppm = slant_ppm;
	}
}

extern "C" void wmsstv_sstv_rx_set_auto_slant(wmsstv_sstv_rx_t *rx, int enabled)
{
	if (rx != NULL) {
		rx->auto_slant_enabled = enabled ? 1 : 0;
	}
}

extern "C" void wmsstv_sstv_rx_feed(wmsstv_sstv_rx_t *rx, const int16_t *pcm_in, int32_t count)
{
	const wmsstv_dsp_vtable_t *vt;
	int32_t offset = 0;

	if (rx == NULL || pcm_in == NULL || count <= 0) {
		return;
	}
	vt = wmsstv_dsp_get_vtable();

	while (offset < count) {
		int32_t n = count - offset;
		int32_t i;
		if (n > RX_FEED_CHUNK) {
			n = RX_FEED_CHUNK;
		}
		vt->sstv_fm_demod(&rx->fm_state, pcm_in + offset, rx->chunk_freq_q8, n);
		for (i = 0; i < n; ++i) {
			push_demod_sample(rx, rx->chunk_freq_q8[i]);
		}
		offset += n;
	}
}

extern "C" void wmsstv_sstv_rx_flush(wmsstv_sstv_rx_t *rx)
{
	int16_t zeros[RX_FEED_CHUNK];
	int     rounds;
	if (rx == NULL) {
		return;
	}
	memset(zeros, 0, sizeof(zeros));
	/* Feed enough trailing silence (~50 ms) to push final line past FIR delay */
	for (rounds = 0; rounds < 3 && rx->state == RX_STATE_IMAGE; ++rounds) {
		wmsstv_sstv_rx_feed(rx, zeros, RX_FEED_CHUNK);
	}
	/* If final line is still pending right at EOF, emit cleanly */
	if (rx->state == RX_STATE_IMAGE && rx->have_cur_sync && rx->spec != NULL &&
	    rx->cur_sync_line < rx->spec->sync_lines) {
		decode_and_emit_line(rx, rx->cur_sync_line, rx->cur_sync_end_q16);
		finish_image(rx);
	}
}

extern "C" void wmsstv_sstv_rx_get_status(const wmsstv_sstv_rx_t *rx, wmsstv_sstv_rx_status_t *out_status)
{
	if (rx == NULL || out_status == NULL) {
		return;
	}
	memset(out_status, 0, sizeof(*out_status));
	out_status->active_mode           = (rx->spec != NULL) ? rx->spec->id : WMSSTV_MODE_UNKNOWN;
	out_status->receiving_image       = (rx->state == RX_STATE_IMAGE) ? 1 : 0;
	out_status->sync_locked           = rx->sync_locked;
	out_status->lines_received        = rx->lines_emitted;
	out_status->total_lines           = (rx->spec != NULL) ? rx->spec->height : 0U;
	out_status->current_freq_hz       = rx->last_freq_hz;
	out_status->estimated_slant_ppm   = rx->estimated_slant_ppm;
	out_status->manual_freq_offset_hz = rx->manual_freq_offset_hz;
	out_status->manual_slant_ppm      = rx->manual_slant_ppm;
	out_status->sync_hits             = rx->sync_hits;
	out_status->sync_misses           = rx->sync_misses;
}
