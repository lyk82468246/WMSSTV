/*
 * tests/sstv_bench/bench_sstv.cpp -- Full 10-mode SSTV loopback, harsh-channel
 *                                    stress tests, RTF benchmark & WAV/PNG export
 *
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <windows.h>

#include "common/compat_types.h"
#include "dsp_hal/cpu_probe.h"
#include "modems/sstv/sstv_modes.h"
#include "modems/sstv/sstv_tx.h"
#include "modems/sstv/sstv_rx.h"
#include "modems/sstv/sstv_image.h"
#include "wav_io.h"

#define SSTV_CHECK(cond, msg) \
	do { \
		if (!(cond)) { \
			fprintf(stderr, "[FAIL] %s (%s:%d)\n", (msg), __FILE__, __LINE__); \
			return 1; \
		} \
	} while (0)

static const double kPi = 3.14159265358979323846;

/* Generate deterministic test image:
 * - Left vertical reference edge at x = w/8 (full height) for exact slant measurement
 * - Top 45%: 8 SMPTE color bars
 * - Mid 30%: smooth grayscale ramp 0..255
 * - Bot 25%: 16x16 checkerboard */
static void generate_test_pattern(uint8_t *rgb, uint16_t w, uint16_t h)
{
	static const uint8_t bars[8][3] = {
		{235, 235, 235}, {235, 235,  16}, { 16, 235, 235}, { 16, 235,  16},
		{235,  16, 235}, {235,  16,  16}, { 16,  16, 235}, { 16,  16,  16}
	};
	uint16_t x, y;
	uint16_t edge_x = (uint16_t)(w / 8U);
	uint16_t band   = (uint16_t)(w / 20U);

	for (y = 0; y < h; ++y) {
		for (x = 0; x < w; ++x) {
			uint8_t r, g, b;
			if (x >= (uint16_t)(edge_x - band) && x < edge_x) {
				r = 16; g = 16; b = 16;
			} else if (x >= edge_x && x < (uint16_t)(edge_x + band)) {
				r = 240; g = 240; b = 240;
			} else if (y < (uint16_t)((h * 45U) / 100U)) {
				int idx = ((int)x * 8) / (int)w;
				if (idx > 7) { idx = 7; }
				r = bars[idx][0]; g = bars[idx][1]; b = bars[idx][2];
			} else if (y < (uint16_t)((h * 75U) / 100U)) {
				uint8_t v = (uint8_t)(((uint32_t)x * 255U) / (uint32_t)(w - 1U));
				r = v; g = v; b = v;
			} else {
				int cx = ((int)x / 16) & 1;
				int cy = ((int)y / 16) & 1;
				uint8_t v = ((cx ^ cy) != 0) ? 235U : 20U;
				r = v; g = v; b = v;
			}
			rgb[((size_t)y * (size_t)w + (size_t)x) * 3U + 0U] = r;
			rgb[((size_t)y * (size_t)w + (size_t)x) * 3U + 1U] = g;
			rgb[((size_t)y * (size_t)w + (size_t)x) * 3U + 2U] = b;
		}
	}
}

static void compute_psnr(
	const uint8_t *ref, const uint8_t *dec, uint16_t w, uint16_t h,
	double *out_rgb_psnr, double *out_y_psnr, double *out_mse)
{
	double   sum_rgb = 0.0;
	double   sum_y   = 0.0;
	uint16_t x, y;
	/* Skip 2-pixel outer border to avoid edge-truncation artifacts */
	uint16_t y0 = 2U, y1 = (uint16_t)(h - 2U);
	uint16_t x0 = 2U, x1 = (uint16_t)(w - 2U);
	double   n_pix = (double)(y1 - y0) * (double)(x1 - x0);

	for (y = y0; y < y1; ++y) {
		for (x = x0; x < x1; ++x) {
			size_t off = ((size_t)y * (size_t)w + (size_t)x) * 3U;
			double dr = (double)ref[off + 0U] - (double)dec[off + 0U];
			double dg = (double)ref[off + 1U] - (double)dec[off + 1U];
			double db = (double)ref[off + 2U] - (double)dec[off + 2U];
			uint8_t yr, yd, cr, cb;
			double dy;
			sum_rgb += dr * dr + dg * dg + db * db;
			wmsstv_rgb_to_ycbcr(ref[off + 0U], ref[off + 1U], ref[off + 2U], &yr, &cr, &cb);
			wmsstv_rgb_to_ycbcr(dec[off + 0U], dec[off + 1U], dec[off + 2U], &yd, &cr, &cb);
			dy = (double)yr - (double)yd;
			sum_y += dy * dy;
		}
	}

	{
		double mse_rgb = sum_rgb / (n_pix * 3.0);
		double mse_y   = sum_y / n_pix;
		if (out_mse != NULL)      { *out_mse      = mse_rgb; }
		if (out_rgb_psnr != NULL) { *out_rgb_psnr = (mse_rgb > 1e-9) ? (10.0 * log10(255.0 * 255.0 / mse_rgb)) : 99.0; }
		if (out_y_psnr != NULL)   { *out_y_psnr   = (mse_y   > 1e-9) ? (10.0 * log10(255.0 * 255.0 / mse_y))   : 99.0; }
	}
}

/* Measure horizontal drift (in pixels) of the full-height vertical edge at x = w/8
 * between top rows (y=12..28) and bottom rows (y=h-28..h-12). */
static double measure_vertical_edge_drift(const uint8_t *dec, uint16_t w, uint16_t h)
{
	int edge_nom = (int)(w / 8U);
	int search_lo = edge_nom - (int)(w / 24U);
	int search_hi = edge_nom + (int)(w / 24U);
	int bands[2][2];
	double pos[2];
	int b;

	bands[0][0] = 12;          bands[0][1] = 28;
	bands[1][0] = (int)h - 28; bands[1][1] = (int)h - 12;
	if (search_lo < 2) { search_lo = 2; }
	if (search_hi > (int)w - 3) { search_hi = (int)w - 3; }

	for (b = 0; b < 2; ++b) {
		double sum_x = 0.0;
		int    cnt   = 0;
		int    y;
		for (y = bands[b][0]; y < bands[b][1]; ++y) {
			int x;
			for (x = search_lo; x < search_hi; ++x) {
				size_t o0 = ((size_t)y * (size_t)w + (size_t)x) * 3U;
				size_t o1 = ((size_t)y * (size_t)w + (size_t)(x + 1)) * 3U;
				double l0 = 0.299 * dec[o0] + 0.587 * dec[o0 + 1U] + 0.114 * dec[o0 + 2U];
				double l1 = 0.299 * dec[o1] + 0.587 * dec[o1 + 1U] + 0.114 * dec[o1 + 2U];
				if (l0 < 128.0 && l1 >= 128.0) {
					double frac = (128.0 - l0) / (l1 - l0);
					sum_x += (double)x + frac;
					cnt += 1;
					break;
				}
			}
		}
		pos[b] = (cnt > 0) ? (sum_x / (double)cnt) : (double)edge_nom;
	}
	return fabs(pos[1] - pos[0]);
}

/* Deterministic LCG + Box-Muller AWGN calibrated to exact SNR (dB) */
static double lcg_uniform(uint32_t *state)
{
	*state = (*state) * 1664525U + 1013904223U;
	return ((double)((*state) >> 8) + 0.5) / 16777216.0;
}

static void add_awgn_snr_db(int16_t *pcm, size_t count, double snr_db, uint32_t seed)
{
	double   sig_pow = 0.0;
	double   noise_std;
	size_t   i;
	uint32_t rng = seed;

	for (i = 0; i < count; ++i) {
		double v = (double)pcm[i];
		sig_pow += v * v;
	}
	sig_pow /= (double)count;
	noise_std = sqrt(sig_pow / pow(10.0, snr_db / 10.0));

	for (i = 0; i < count; ++i) {
		double u1 = lcg_uniform(&rng);
		double u2 = lcg_uniform(&rng);
		double z0 = sqrt(-2.0 * log(u1)) * cos(2.0 * kPi * u2);
		double s  = (double)pcm[i] + z0 * noise_std;
		if (s >  32767.0) { s =  32767.0; }
		if (s < -32768.0) { s = -32768.0; }
		pcm[i] = (int16_t)s;
	}
}

/* Analytic signal (31-tap windowed Hilbert FIR) single-sideband frequency shift */
static void apply_ssb_freq_offset(int16_t *pcm, size_t count, uint32_t sample_rate, double offset_hz)
{
	const int half = 15;
	const int len  = 31;
	double    h[31];
	int16_t  *src = (int16_t *)malloc(count * sizeof(int16_t));
	size_t    n;
	int       k;
	double    w = 2.0 * kPi * offset_hz / (double)sample_rate;

	if (src == NULL) {
		return;
	}
	memcpy(src, pcm, count * sizeof(int16_t));

	for (k = 0; k < len; ++k) {
		int m = k - half;
		if (m == 0 || ((m & 1) == 0)) {
			h[k] = 0.0;
		} else {
			double win = 0.54 - 0.46 * cos(2.0 * kPi * (double)k / (double)(len - 1));
			h[k] = (2.0 / (kPi * (double)m)) * win;
		}
	}

	for (n = 0; n < count; ++n) {
		double re = (double)src[n];
		double im = 0.0;
		double c  = cos(w * (double)n);
		double sn = sin(w * (double)n);
		double y;
		for (k = 0; k < len; ++k) {
			if (h[k] != 0.0) {
				int64_t idx = (int64_t)n - (int64_t)(k - half);
				if (idx >= 0 && (size_t)idx < count) {
					im += h[k] * (double)src[idx];
				}
			}
		}
		y = re * c - im * sn;
		if (y >  32767.0) { y =  32767.0; }
		if (y < -32768.0) { y = -32768.0; }
		pcm[n] = (int16_t)y;
	}
	free(src);
}

/* Cubic Catmull-Rom resampler to simulate +/-1.0% (+/-10000 ppm) PDA crystal drift */
static int resample_clock_drift(
	const int16_t *src, size_t src_count, double drift_ppm,
	int16_t **out_dst, size_t *out_count)
{
	double   scale = 1.0 + drift_ppm / 1000000.0;
	size_t   dst_n = (size_t)((double)src_count * scale);
	int16_t *dst   = (int16_t *)malloc(dst_n * sizeof(int16_t));
	size_t   i;

	if (dst == NULL) {
		return 0;
	}
	for (i = 0; i < dst_n; ++i) {
		double pos = (double)i / scale;
		int64_t idx = (int64_t)pos;
		double t = pos - (double)idx;
		int64_t i0 = (idx > 0) ? (idx - 1) : 0;
		int64_t i1 = (idx < (int64_t)src_count) ? idx : ((int64_t)src_count - 1);
		int64_t i2 = (idx + 1 < (int64_t)src_count) ? (idx + 1) : ((int64_t)src_count - 1);
		int64_t i3 = (idx + 2 < (int64_t)src_count) ? (idx + 2) : ((int64_t)src_count - 1);
		double y0 = (double)src[i0], y1 = (double)src[i1], y2 = (double)src[i2], y3 = (double)src[i3];
		double a0 = -0.5 * y0 + 1.5 * y1 - 1.5 * y2 + 0.5 * y3;
		double a1 =  1.0 * y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
		double a2 = -0.5 * y0 + 0.5 * y2;
		double a3 = y1;
		double v  = ((a0 * t + a1) * t + a2) * t + a3;
		if (v >  32767.0) { v =  32767.0; }
		if (v < -32768.0) { v = -32768.0; }
		dst[i] = (int16_t)v;
	}
	*out_dst   = dst;
	*out_count = dst_n;
	return 1;
}

struct rx_capture_t {
	wmsstv_sstv_mode_id_t vis_mode;
	int                   vis_count;
	int                   completed;
	uint16_t              lines_seen;
	uint16_t              width;
	uint16_t              height;
	uint8_t              *rgb_buf;
};

static void cb_on_vis(void *ud, wmsstv_sstv_mode_id_t mode, uint8_t vis_code)
{
	struct rx_capture_t *cap = (struct rx_capture_t *)ud;
	WMSSTV_UNUSED(vis_code);
	cap->vis_mode   = mode;
	cap->vis_count += 1;
}

static void cb_on_row(void *ud, uint16_t y, const uint8_t *rgb_row, uint16_t width)
{
	struct rx_capture_t *cap = (struct rx_capture_t *)ud;
	if (cap->rgb_buf != NULL && y < cap->height && width == cap->width) {
		memcpy(cap->rgb_buf + (size_t)y * (size_t)width * 3U, rgb_row, (size_t)width * 3U);
		cap->lines_seen += 1U;
	}
}

static void cb_on_done(void *ud, wmsstv_sstv_mode_id_t mode, uint16_t w, uint16_t h)
{
	struct rx_capture_t *cap = (struct rx_capture_t *)ud;
	WMSSTV_UNUSED(mode); WMSSTV_UNUSED(w); WMSSTV_UNUSED(h);
	cap->completed += 1;
}

static int encode_mode_to_pcm(
	wmsstv_sstv_mode_id_t mode, uint32_t sample_rate,
	const uint8_t *ref_rgb, uint16_t w, uint16_t h,
	int16_t **out_pcm, size_t *out_count)
{
	wmsstv_sstv_tx_t *tx = wmsstv_sstv_tx_create(sample_rate);
	size_t   lead_pad = (size_t)(sample_rate / 20U); /* 50 ms lead-in silence */
	size_t   tail_pad = (size_t)(sample_rate / 10U); /* 100 ms tail silence */
	size_t   cap_samples;
	int16_t *pcm;
	size_t   pos;
	int32_t  n;

	if (tx == NULL || !wmsstv_sstv_tx_start(tx, mode, ref_rgb, w, h, 26000)) {
		wmsstv_sstv_tx_destroy(tx);
		return 0;
	}
	cap_samples = (size_t)wmsstv_sstv_tx_total_samples(tx) + lead_pad + tail_pad + 4096U;
	pcm = (int16_t *)calloc(cap_samples, sizeof(int16_t));
	if (pcm == NULL) {
		wmsstv_sstv_tx_destroy(tx);
		return 0;
	}
	pos = lead_pad;
	while ((n = wmsstv_sstv_tx_generate(tx, pcm + pos, 2048)) > 0) {
		pos += (size_t)n;
		if (pos + 2048U >= cap_samples) {
			break;
		}
	}
	wmsstv_sstv_tx_destroy(tx);
	*out_pcm   = pcm;
	*out_count = pos + tail_pad;
	return 1;
}

static int decode_pcm_to_rgb(
	const int16_t *pcm, size_t count, uint32_t sample_rate,
	uint16_t w, uint16_t h, uint8_t *dec_rgb,
	struct rx_capture_t *out_cap, wmsstv_sstv_rx_status_t *out_st)
{
	wmsstv_sstv_rx_callbacks_t cbs;
	wmsstv_sstv_rx_t          *rx;
	size_t                     off = 0U;

	memset(out_cap, 0, sizeof(*out_cap));
	out_cap->vis_mode = WMSSTV_MODE_UNKNOWN;
	out_cap->width    = w;
	out_cap->height   = h;
	out_cap->rgb_buf  = dec_rgb;
	memset(dec_rgb, 0, (size_t)w * (size_t)h * 3U);

	memset(&cbs, 0, sizeof(cbs));
	cbs.on_vis_detected   = cb_on_vis;
	cbs.on_scanline_ready = cb_on_row;
	cbs.on_image_complete = cb_on_done;
	cbs.user_data         = out_cap;

	rx = wmsstv_sstv_rx_create(sample_rate, &cbs);
	if (rx == NULL) {
		return 0;
	}
	while (off < count) {
		int32_t chunk = (count - off > 1024U) ? 1024 : (int32_t)(count - off);
		wmsstv_sstv_rx_feed(rx, pcm + off, chunk);
		off += (size_t)chunk;
	}
	wmsstv_sstv_rx_flush(rx);
	if (out_st != NULL) {
		wmsstv_sstv_rx_get_status(rx, out_st);
	}
	wmsstv_sstv_rx_destroy(rx);
	return 1;
}

static int run_clean_10mode_tests(uint32_t sample_rate)
{
	int m;
	int fails = 0;
	printf("\n--- 10-Mode Clean Loopback (%u Hz) ---\n", (unsigned int)sample_rate);
	printf("%-12s | VIS | Res     | Lines   | RGB PSNR | Y PSNR   | MSE     | Status\n", "Mode");
	printf("-------------+-----+---------+---------+----------+----------+---------+-------\n");

	for (m = 0; m < (int)WMSSTV_MODE_COUNT; ++m) {
		const wmsstv_sstv_mode_spec_t *sp = wmsstv_sstv_get_mode_spec((wmsstv_sstv_mode_id_t)m);
		size_t   img_bytes = (size_t)sp->width * (size_t)sp->height * 3U;
		uint8_t *ref_rgb   = (uint8_t *)malloc(img_bytes);
		uint8_t *dec_rgb   = (uint8_t *)malloc(img_bytes);
		int16_t *pcm       = NULL;
		size_t   pcm_cnt   = 0U;
		struct rx_capture_t     cap;
		wmsstv_sstv_rx_status_t st;
		double rgb_psnr = 0.0, y_psnr = 0.0, mse = 0.0;
		double min_rgb_psnr = (sp->family == WMSSTV_FAMILY_MARTIN || sp->family == WMSSTV_FAMILY_SCOTTIE) ? 30.0 : 26.0;
		double min_y_psnr   = (sp->id == WMSSTV_MODE_ROBOT_36) ? 30.0 : min_rgb_psnr;
		int    ok;

		SSTV_CHECK(ref_rgb != NULL && dec_rgb != NULL, "alloc test images");
		generate_test_pattern(ref_rgb, sp->width, sp->height);
		SSTV_CHECK(encode_mode_to_pcm(sp->id, sample_rate, ref_rgb, sp->width, sp->height, &pcm, &pcm_cnt), "encode mode");

		/* Also exercise WAV round-trip on Martin M1 */
		if (sp->id == WMSSTV_MODE_MARTIN_M1) {
			uint32_t wr = 0U;
			int16_t *wpcm = NULL;
			size_t   wcnt = 0U;
			SSTV_CHECK(wav_write_mono16("_tmp_roundtrip.wav", sample_rate, pcm, pcm_cnt), "wav write");
			SSTV_CHECK(wav_read_mono16("_tmp_roundtrip.wav", &wr, &wpcm, &wcnt), "wav read");
			remove("_tmp_roundtrip.wav");
			SSTV_CHECK(wr == sample_rate && wcnt == pcm_cnt, "wav metadata match");
			free(pcm);
			pcm = wpcm;
		}

		SSTV_CHECK(decode_pcm_to_rgb(pcm, pcm_cnt, sample_rate, sp->width, sp->height, dec_rgb, &cap, &st), "decode mode");
		compute_psnr(ref_rgb, dec_rgb, sp->width, sp->height, &rgb_psnr, &y_psnr, &mse);

		ok = (cap.vis_count == 1) && (cap.vis_mode == sp->id) &&
		     (cap.lines_seen == sp->height) &&
		     (rgb_psnr >= min_rgb_psnr) && (y_psnr >= min_y_psnr);

		printf("%-12s | %3u | %3ux%-3u | %3u/%-3u | %6.2f dB | %6.2f dB | %7.2f | %s\n",
			sp->name, (unsigned int)sp->vis_code,
			(unsigned int)sp->width, (unsigned int)sp->height,
			(unsigned int)cap.lines_seen, (unsigned int)sp->height,
			rgb_psnr, y_psnr, mse, ok ? "PASS" : "FAIL");

		free(pcm);
		free(ref_rgb);
		free(dec_rgb);
		if (!ok) { fails += 1; }
	}
	return (fails == 0) ? 0 : 1;
}

static int run_harsh_channel_tests(uint32_t sample_rate)
{
	static const wmsstv_sstv_mode_id_t stress_modes[4] = {
		WMSSTV_MODE_MARTIN_M1, WMSSTV_MODE_SCOTTIE_S1,
		WMSSTV_MODE_ROBOT_36,  WMSSTV_MODE_PD_120
	};
	int i;
	int fails = 0;

	printf("\n--- Harsh Channel Stress Tests (%u Hz) ---\n", (unsigned int)sample_rate);
	printf("%-10s | %-18s | VIS | Lines   | RGB PSNR | Drift(px) | Slant(ppm) | Status\n", "Mode", "Impairment");
	printf("-----------+--------------------+-----+---------+----------+-----------+------------+-------\n");

	for (i = 0; i < 4; ++i) {
		const wmsstv_sstv_mode_spec_t *sp = wmsstv_sstv_get_mode_spec(stress_modes[i]);
		size_t   img_bytes = (size_t)sp->width * (size_t)sp->height * 3U;
		uint8_t *ref_rgb   = (uint8_t *)malloc(img_bytes);
		uint8_t *dec_rgb   = (uint8_t *)malloc(img_bytes);
		int16_t *clean_pcm = NULL;
		size_t   clean_cnt = 0U;
		int      t;

		SSTV_CHECK(ref_rgb != NULL && dec_rgb != NULL, "alloc stress buffers");
		generate_test_pattern(ref_rgb, sp->width, sp->height);
		SSTV_CHECK(encode_mode_to_pcm(sp->id, sample_rate, ref_rgb, sp->width, sp->height, &clean_pcm, &clean_cnt), "encode stress");

		/* 5 harsh scenarios per mode: AWGN 12 dB, +25 Hz, -25 Hz, +1.0% drift, -1.0% drift */
		for (t = 0; t < 5; ++t) {
			const char *label = "";
			int16_t    *imp_pcm = NULL;
			size_t      imp_cnt = clean_cnt;
			struct rx_capture_t     cap;
			wmsstv_sstv_rx_status_t st;
			double rgb_psnr = 0.0, y_psnr = 0.0, mse = 0.0, drift_px = 0.0;
			int    ok = 0;

			if (t == 0) {
				label = "AWGN 12 dB";
				imp_pcm = (int16_t *)malloc(clean_cnt * sizeof(int16_t));
				memcpy(imp_pcm, clean_pcm, clean_cnt * sizeof(int16_t));
				add_awgn_snr_db(imp_pcm, imp_cnt, 12.0, 0x12345678U + (uint32_t)i);
			} else if (t == 1 || t == 2) {
				double df = (t == 1) ? 25.0 : -25.0;
				label = (t == 1) ? "SSB +25 Hz" : "SSB -25 Hz";
				imp_pcm = (int16_t *)malloc(clean_cnt * sizeof(int16_t));
				memcpy(imp_pcm, clean_pcm, clean_cnt * sizeof(int16_t));
				apply_ssb_freq_offset(imp_pcm, imp_cnt, sample_rate, df);
			} else {
				double ppm = (t == 3) ? 10000.0 : -10000.0;
				label = (t == 3) ? "Clock +1.0%" : "Clock -1.0%";
				SSTV_CHECK(resample_clock_drift(clean_pcm, clean_cnt, ppm, &imp_pcm, &imp_cnt), "resample drift");
			}

			SSTV_CHECK(decode_pcm_to_rgb(imp_pcm, imp_cnt, sample_rate, sp->width, sp->height, dec_rgb, &cap, &st), "decode stress");
			compute_psnr(ref_rgb, dec_rgb, sp->width, sp->height, &rgb_psnr, &y_psnr, &mse);
			drift_px = measure_vertical_edge_drift(dec_rgb, sp->width, sp->height);

			if (t == 0) {
				ok = (cap.vis_mode == sp->id) && (cap.lines_seen == sp->height) && (rgb_psnr >= 20.0);
			} else if (t == 1 || t == 2) {
				ok = (cap.vis_mode == sp->id) && (cap.lines_seen == sp->height) && (rgb_psnr >= 18.0);
			} else {
				ok = (cap.vis_mode == sp->id) && (cap.lines_seen == sp->height) && (drift_px < 3.0);
			}

			printf("%-10s | %-18s | %3s | %3u/%-3u | %6.2f dB | %9.2f | %10ld | %s\n",
				sp->name, label, (cap.vis_mode == sp->id) ? "OK" : "ERR",
				(unsigned int)cap.lines_seen, (unsigned int)sp->height,
				rgb_psnr, drift_px, (long)st.estimated_slant_ppm, ok ? "PASS" : "FAIL");

			free(imp_pcm);
			if (!ok) { fails += 1; }
		}
		free(clean_pcm);
		free(ref_rgb);
		free(dec_rgb);
	}
	return (fails == 0) ? 0 : 1;
}

static int run_perf_benchmark(uint32_t sample_rate)
{
	const wmsstv_sstv_mode_spec_t *sp = wmsstv_sstv_get_mode_spec(WMSSTV_MODE_MARTIN_M1);
	size_t   img_bytes = (size_t)sp->width * (size_t)sp->height * 3U;
	uint8_t *ref_rgb   = (uint8_t *)malloc(img_bytes);
	uint8_t *dec_rgb   = (uint8_t *)malloc(img_bytes);
	int16_t *pcm       = NULL;
	size_t   pcm_cnt   = 0U;
	struct rx_capture_t     cap;
	wmsstv_sstv_rx_status_t st;
	LARGE_INTEGER freq, t0, t1;
	double elapsed_sec, audio_sec, ms_per_sec, rtf;

	SSTV_CHECK(ref_rgb != NULL && dec_rgb != NULL, "alloc perf buffers");
	generate_test_pattern(ref_rgb, sp->width, sp->height);
	SSTV_CHECK(encode_mode_to_pcm(WMSSTV_MODE_MARTIN_M1, sample_rate, ref_rgb, sp->width, sp->height, &pcm, &pcm_cnt), "encode perf");

	QueryPerformanceFrequency(&freq);
	QueryPerformanceCounter(&t0);
	SSTV_CHECK(decode_pcm_to_rgb(pcm, pcm_cnt, sample_rate, sp->width, sp->height, dec_rgb, &cap, &st), "decode perf");
	QueryPerformanceCounter(&t1);

	elapsed_sec = (double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart;
	audio_sec   = (double)pcm_cnt / (double)sample_rate;
	ms_per_sec  = (elapsed_sec / audio_sec) * 1000.0;
	rtf         = audio_sec / ((elapsed_sec > 1e-9) ? elapsed_sec : 1e-9);

	printf("\n--- Host Decode Performance Benchmark (Martin M1 @ %u Hz) ---\n", (unsigned int)sample_rate);
	printf("[PASS] Decoded %.2f s audio in %.2f ms -> %.3f ms / 1s audio (RTF = %.1fx real-time)\n",
		audio_sec, elapsed_sec * 1000.0, ms_per_sec, rtf);

	free(pcm);
	free(ref_rgb);
	free(dec_rgb);
	return 0;
}

int bench_run_sstv_tests(void)
{
	int rc = 0;
	if (run_clean_10mode_tests(11025U) != 0) {
		rc = 1;
	}
	if (run_harsh_channel_tests(11025U) != 0) {
		rc = 1;
	}
	if (run_perf_benchmark(11025U) != 0) {
		rc = 1;
	}
	return rc;
}

int bench_export_samples(const char *out_dir)
{
	static const wmsstv_sstv_mode_id_t modes[4] = {
		WMSSTV_MODE_MARTIN_M1, WMSSTV_MODE_SCOTTIE_S1,
		WMSSTV_MODE_ROBOT_36,  WMSSTV_MODE_PD_120
	};
	const uint32_t sample_rate = 11025U;
	int i;

	if (out_dir == NULL || out_dir[0] == '\0') {
		return 1;
	}
	CreateDirectoryA(out_dir, NULL);

	printf("\n--- Exporting Interop WAV & Decoded PNG Samples to %s ---\n", out_dir);
	for (i = 0; i < 4; ++i) {
		const wmsstv_sstv_mode_spec_t *sp = wmsstv_sstv_get_mode_spec(modes[i]);
		size_t   img_bytes = (size_t)sp->width * (size_t)sp->height * 3U;
		uint8_t *ref_rgb   = (uint8_t *)malloc(img_bytes);
		uint8_t *dec_rgb   = (uint8_t *)malloc(img_bytes);
		int16_t *pcm       = NULL;
		size_t   pcm_cnt   = 0U;
		struct rx_capture_t     cap;
		wmsstv_sstv_rx_status_t st;
		char wav_path[MAX_PATH];
		char png_path[MAX_PATH];

		SSTV_CHECK(ref_rgb != NULL && dec_rgb != NULL, "alloc export buffers");
		generate_test_pattern(ref_rgb, sp->width, sp->height);
		SSTV_CHECK(encode_mode_to_pcm(sp->id, sample_rate, ref_rgb, sp->width, sp->height, &pcm, &pcm_cnt), "encode export");
		SSTV_CHECK(decode_pcm_to_rgb(pcm, pcm_cnt, sample_rate, sp->width, sp->height, dec_rgb, &cap, &st), "decode export");

		_snprintf(wav_path, sizeof(wav_path) - 1, "%s\\%s.wav", out_dir, sp->short_name);
		wav_path[sizeof(wav_path) - 1] = '\0';
		_snprintf(png_path, sizeof(png_path) - 1, "%s\\%s_rx.png", out_dir, sp->short_name);
		png_path[sizeof(png_path) - 1] = '\0';

		SSTV_CHECK(wav_write_mono16(wav_path, sample_rate, pcm, pcm_cnt), "write export wav");
		{
			wchar_t wpng[MAX_PATH];
			MultiByteToWideChar(CP_ACP, 0, png_path, -1, wpng, MAX_PATH);
			SSTV_CHECK(wmsstv_img_save_png_w(wpng, dec_rgb, sp->width, sp->height) != 0, "write export png");
		}
		printf("  [EXPORT] %-10s -> %s (%u samples) & %s\n",
			sp->name, wav_path, (unsigned int)pcm_cnt, png_path);

		free(pcm);
		free(ref_rgb);
		free(dec_rgb);
	}
	return 0;
}
