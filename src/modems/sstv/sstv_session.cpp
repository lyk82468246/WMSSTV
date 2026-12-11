/*
 * sstv_session.cpp -- Threaded real-time SSTV RX/TX session manager
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#include "sstv_session.h"
#include "sstv_tx.h"
#include "sstv_rx.h"
#include "../../audio/audio_engine.h"
#include "../../platform/power_lock.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

#define SSTV_SESS_SR        11025U
#define SSTV_SESS_FFT_N     256
#define SSTV_SESS_MAX_PIX   (WMSSTV_SSTV_MAX_WIDTH * WMSSTV_SSTV_MAX_HEIGHT)
#define SSTV_SESS_PCM_BLK   512

struct wmsstv_sstv_session_t {
	HWND                   notify_hwnd;
	wmsstv_ptt_cb_t        ptt_cb;
	void                  *ptt_ud;

	CRITICAL_SECTION       cs;
	HANDLE                 worker_thread;
	HANDLE                 stop_event;
	volatile LONG          stop_flag;
	volatile LONG          resync_req;

	wmsstv_audio_engine_t *audio;
	wmsstv_sstv_rx_t      *rx;
	wmsstv_sstv_tx_t      *tx;

	wmsstv_session_state_t state;
	wmsstv_sstv_mode_id_t  active_mode;
	wmsstv_sstv_mode_id_t  forced_mode;
	wmsstv_sstv_mode_id_t  tx_mode;

	int32_t                manual_freq_hz;
	int32_t                manual_slant_ppm;
	int                    auto_slant;
	int                    auto_save_png;
	int                    keep_backlight;
	int                    auto_return_rx;
	wmsstv_overlay_cfg_t   overlay;

	uint8_t               *rx_rgb;
	uint16_t               rx_w;
	uint16_t               rx_h;
	uint16_t               rx_lines;

	uint8_t               *tx_rgb;
	uint16_t               tx_w;
	uint16_t               tx_h;
	int                    tx_has_file;
	wchar_t                tx_file_path[MAX_PATH];
	uint16_t               tx_progress_pct;

	uint8_t                spec_bins[WMSSTV_SPEC_BINS];
	int                    spec_ready;
	uint32_t               spec_accum;
	int16_t                pcm_tmp[SSTV_SESS_PCM_BLK];
	int32_t                fft_re[SSTV_SESS_FFT_N];
	int32_t                fft_im[SSTV_SESS_FFT_N];

	int16_t                peak_level;
	int                    clipped;
	uint32_t               rx_overruns;
	uint32_t               tx_underruns;
	uint32_t               images_completed;
	wchar_t                last_saved_path[MAX_PATH];
};

static int16_t g_fft_cos[SSTV_SESS_FFT_N / 2];
static int16_t g_fft_sin[SSTV_SESS_FFT_N / 2];
static int16_t g_fft_win[SSTV_SESS_FFT_N];
static int     g_fft_tables_ready = 0;

static void init_fft_tables(void)
{
	int i;
	if (g_fft_tables_ready) return;
	for (i = 0; i < SSTV_SESS_FFT_N / 2; ++i) {
		double ang = -6.28318530717958647692 * (double)i / (double)SSTV_SESS_FFT_N;
		g_fft_cos[i] = (int16_t)(cos(ang) * 32767.0);
		g_fft_sin[i] = (int16_t)(sin(ang) * 32767.0);
	}
	for (i = 0; i < SSTV_SESS_FFT_N; ++i) {
		double w = 0.5 * (1.0 - cos(6.28318530717958647692 * (double)i / (double)(SSTV_SESS_FFT_N - 1)));
		g_fft_win[i] = (int16_t)(w * 32767.0);
	}
	g_fft_tables_ready = 1;
}

static void compute_spectrum_row(wmsstv_sstv_session_t *s, const int16_t *pcm, uint32_t sr)
{
	int i, j, len, half, step, b;
	uint32_t mag[SSTV_SESS_FFT_N / 2];

	init_fft_tables();
	for (i = 0; i < SSTV_SESS_FFT_N; ++i) {
		s->fft_re[i] = ((int32_t)pcm[i] * (int32_t)g_fft_win[i]) >> 15;
		s->fft_im[i] = 0;
	}
	for (i = 1, j = 0; i < SSTV_SESS_FFT_N; ++i) {
		int bit = SSTV_SESS_FFT_N >> 1;
		for (; j & bit; bit >>= 1) j ^= bit;
		j ^= bit;
		if (i < j) {
			int32_t tr = s->fft_re[i]; s->fft_re[i] = s->fft_re[j]; s->fft_re[j] = tr;
		}
	}
	for (len = 2; len <= SSTV_SESS_FFT_N; len <<= 1) {
		half = len >> 1;
		step = SSTV_SESS_FFT_N / len;
		for (i = 0; i < SSTV_SESS_FFT_N; i += len) {
			for (j = 0; j < half; ++j) {
				int idx = j * step;
				int32_t wr = g_fft_cos[idx], wi = g_fft_sin[idx];
				int32_t ur = s->fft_re[i + j], ui = s->fft_im[i + j];
				int32_t vr = (s->fft_re[i + j + half] * wr - s->fft_im[i + j + half] * wi) >> 15;
				int32_t vi = (s->fft_re[i + j + half] * wi + s->fft_im[i + j + half] * wr) >> 15;
				s->fft_re[i + j]        = (ur + vr) >> 1;
				s->fft_im[i + j]        = (ui + vi) >> 1;
				s->fft_re[i + j + half] = (ur - vr) >> 1;
				s->fft_im[i + j + half] = (ui - vi) >> 1;
			}
		}
	}
	for (i = 0; i < SSTV_SESS_FFT_N / 2; ++i) {
		int32_t ar = s->fft_re[i] < 0 ? -s->fft_re[i] : s->fft_re[i];
		int32_t ai = s->fft_im[i] < 0 ? -s->fft_im[i] : s->fft_im[i];
		mag[i] = (uint32_t)((ar > ai) ? (ar + (ai >> 1)) : (ai + (ar >> 1)));
	}

	EnterCriticalSection(&s->cs);
	for (b = 0; b < WMSSTV_SPEC_BINS; ++b) {
		uint32_t freq = WMSSTV_SPEC_FREQ_MIN +
			((uint32_t)b * (WMSSTV_SPEC_FREQ_MAX - WMSSTV_SPEC_FREQ_MIN)) / (WMSSTV_SPEC_BINS - 1U);
		uint32_t pos_q8 = (freq * SSTV_SESS_FFT_N * 256U) / sr;
		uint32_t k0 = pos_q8 >> 8;
		uint32_t frac = pos_q8 & 255U;
		uint32_t m, v;
		if (k0 >= (SSTV_SESS_FFT_N / 2) - 1) k0 = (SSTV_SESS_FFT_N / 2) - 2;
		m = ((mag[k0] * (256U - frac)) + (mag[k0 + 1] * frac)) >> 8;
		v = 0;
		if (m > 0) {
			/* Fast log-like compression into 0..255 */
			double db = 20.0 * log10((double)m + 1.0) - 18.0;
			int iv = (int)(db * 4.8);
			if (iv < 0) iv = 0;
			if (iv > 255) iv = 255;
			v = (uint32_t)iv;
		}
		s->spec_bins[b] = (uint8_t)v;
	}
	s->spec_ready = 1;
	LeaveCriticalSection(&s->cs);
	if (s->notify_hwnd != NULL) {
		PostMessage(s->notify_hwnd, WM_APP_SSTV_SPECTRUM, 0, 0);
	}
}

static void sess_on_vis(void *ud, wmsstv_sstv_mode_id_t mode, uint8_t vis_code)
{
	wmsstv_sstv_session_t *s = (wmsstv_sstv_session_t *)ud;
	const wmsstv_sstv_mode_spec_t *spec = wmsstv_sstv_get_mode_spec(mode);
	WMSSTV_UNUSED(vis_code);
	if (!s || !spec) return;

	EnterCriticalSection(&s->cs);
	s->active_mode = mode;
	s->rx_w = spec->width;
	s->rx_h = spec->height;
	s->rx_lines = 0;
	if (s->rx_rgb != NULL) {
		memset(s->rx_rgb, 0, (size_t)spec->width * (size_t)spec->height * 3U);
	}
	LeaveCriticalSection(&s->cs);

	if (s->notify_hwnd != NULL) {
		PostMessage(s->notify_hwnd, WM_APP_SSTV_STATUS, (WPARAM)s->state, (LPARAM)mode);
	}
}

static void sess_on_scanline(void *ud, uint16_t y, const uint8_t *rgb24_row, uint16_t width)
{
	wmsstv_sstv_session_t *s = (wmsstv_sstv_session_t *)ud;
	if (!s || !rgb24_row) return;

	EnterCriticalSection(&s->cs);
	if (s->rx_rgb != NULL && y < s->rx_h && width == s->rx_w) {
		memcpy(s->rx_rgb + (size_t)y * (size_t)width * 3U, rgb24_row, (size_t)width * 3U);
		if (y + 1U > s->rx_lines) {
			s->rx_lines = (uint16_t)(y + 1U);
		}
	}
	LeaveCriticalSection(&s->cs);

	if (s->notify_hwnd != NULL) {
		PostMessage(s->notify_hwnd, WM_APP_SSTV_SCANLINE, (WPARAM)y, (LPARAM)y);
	}
}

static void sess_on_complete(void *ud, wmsstv_sstv_mode_id_t mode, uint16_t width, uint16_t height)
{
	wmsstv_sstv_session_t *s = (wmsstv_sstv_session_t *)ud;
	int do_autosave = 0;
	WMSSTV_UNUSED(width);
	WMSSTV_UNUSED(height);
	if (!s) return;

	EnterCriticalSection(&s->cs);
	s->active_mode = mode;
	s->images_completed++;
	do_autosave = s->auto_save_png;
	LeaveCriticalSection(&s->cs);

	if (do_autosave) {
		wmsstv_sstv_session_save_rx_png_w(s, NULL);
	}
	if (s->notify_hwnd != NULL) {
		PostMessage(s->notify_hwnd, WM_APP_SSTV_STATUS, (WPARAM)s->state, (LPARAM)mode);
	}
}

extern "C" wmsstv_sstv_session_t *wmsstv_sstv_session_create(
	HWND notify_hwnd, wmsstv_ptt_cb_t ptt_cb, void *ptt_ud)
{
	wmsstv_sstv_session_t *s;
	wmsstv_audio_config_t acfg;
	wmsstv_sstv_rx_callbacks_t cb;

	s = (wmsstv_sstv_session_t *)calloc(1, sizeof(wmsstv_sstv_session_t));
	if (!s) return NULL;

	s->notify_hwnd = notify_hwnd;
	s->ptt_cb = ptt_cb;
	s->ptt_ud = ptt_ud;
	s->active_mode = WMSSTV_MODE_UNKNOWN;
	s->forced_mode = WMSSTV_MODE_UNKNOWN;
	s->tx_mode = WMSSTV_MODE_MARTIN_M1;
	s->auto_slant = 1;
	s->auto_save_png = 1;
	s->keep_backlight = 1;
	s->auto_return_rx = 1;
	wmsstv_overlay_defaults(&s->overlay);
	InitializeCriticalSection(&s->cs);
	s->stop_event = CreateEvent(NULL, TRUE, FALSE, NULL);

	s->rx_rgb = (uint8_t *)calloc(1, (size_t)SSTV_SESS_MAX_PIX * 3U);
	s->tx_rgb = (uint8_t *)calloc(1, (size_t)SSTV_SESS_MAX_PIX * 3U);
	wmsstv_audio_config_defaults(&acfg);
	acfg.sample_rate = SSTV_SESS_SR;
	s->audio = wmsstv_audio_create(&acfg);
	s->tx = wmsstv_sstv_tx_create(SSTV_SESS_SR);
	memset(&cb, 0, sizeof(cb));
	cb.on_vis_detected = sess_on_vis;
	cb.on_scanline_ready = sess_on_scanline;
	cb.on_image_complete = sess_on_complete;
	cb.user_data = s;
	s->rx = wmsstv_sstv_rx_create(SSTV_SESS_SR, &cb);

	if (!s->stop_event || !s->rx_rgb || !s->tx_rgb || !s->audio || !s->tx || !s->rx) {
		wmsstv_sstv_session_destroy(s);
		return NULL;
	}
	wmsstv_sstv_session_prepare_test_card(s, WMSSTV_MODE_MARTIN_M1);
	return s;
}

extern "C" void wmsstv_sstv_session_destroy(wmsstv_sstv_session_t *s)
{
	if (!s) return;
	wmsstv_sstv_session_stop(s);
	if (s->rx) wmsstv_sstv_rx_destroy(s->rx);
	if (s->tx) wmsstv_sstv_tx_destroy(s->tx);
	if (s->audio) wmsstv_audio_destroy(s->audio);
	if (s->rx_rgb) free(s->rx_rgb);
	if (s->tx_rgb) free(s->tx_rgb);
	if (s->stop_event) CloseHandle(s->stop_event);
	DeleteCriticalSection(&s->cs);
	free(s);
}

extern "C" void wmsstv_sstv_session_set_forced_mode(wmsstv_sstv_session_t *s, wmsstv_sstv_mode_id_t mode)
{
	if (!s) return;
	EnterCriticalSection(&s->cs);
	s->forced_mode = mode;
	if (mode != WMSSTV_MODE_UNKNOWN) {
		const wmsstv_sstv_mode_spec_t *spec = wmsstv_sstv_get_mode_spec(mode);
		if (spec) {
			s->active_mode = mode;
			s->rx_w = spec->width;
			s->rx_h = spec->height;
			s->rx_lines = 0;
		}
	}
	LeaveCriticalSection(&s->cs);
	InterlockedExchange((LPLONG)&s->resync_req, 1);
}

extern "C" void wmsstv_sstv_session_set_adjustments(
	wmsstv_sstv_session_t *s, int32_t freq_hz, int32_t slant_ppm, int auto_slant)
{
	if (!s) return;
	EnterCriticalSection(&s->cs);
	s->manual_freq_hz = freq_hz;
	s->manual_slant_ppm = slant_ppm;
	s->auto_slant = auto_slant ? 1 : 0;
	LeaveCriticalSection(&s->cs);
	if (s->rx) {
		wmsstv_sstv_rx_set_adjustments(s->rx, freq_hz, slant_ppm);
		wmsstv_sstv_rx_set_auto_slant(s->rx, auto_slant ? 1 : 0);
	}
}

extern "C" void wmsstv_sstv_session_set_options(wmsstv_sstv_session_t *s, int auto_save_png, int keep_backlight)
{
	if (!s) return;
	EnterCriticalSection(&s->cs);
	s->auto_save_png = auto_save_png ? 1 : 0;
	s->keep_backlight = keep_backlight ? 1 : 0;
	LeaveCriticalSection(&s->cs);
	if (s->state != WMSSTV_SESS_IDLE) {
		wmsstv_power_lock_acquire(keep_backlight ? 1 : 0);
	}
}

extern "C" void wmsstv_sstv_session_set_overlay(wmsstv_sstv_session_t *s, const wmsstv_overlay_cfg_t *cfg)
{
	if (!s || !cfg) return;
	EnterCriticalSection(&s->cs);
	s->overlay = *cfg;
	LeaveCriticalSection(&s->cs);
}

extern "C" void wmsstv_sstv_session_get_overlay(wmsstv_sstv_session_t *s, wmsstv_overlay_cfg_t *out_cfg)
{
	if (!s || !out_cfg) return;
	EnterCriticalSection(&s->cs);
	*out_cfg = s->overlay;
	LeaveCriticalSection(&s->cs);
}

static int rebuild_tx_locked(wmsstv_sstv_session_t *s, wmsstv_sstv_mode_id_t mode)
{
	const wmsstv_sstv_mode_spec_t *spec = wmsstv_sstv_get_mode_spec(mode);
	if (!spec) spec = wmsstv_sstv_get_mode_spec(WMSSTV_MODE_MARTIN_M1);
	if (!spec || !s->tx_rgb) return 0;

	if (s->tx_has_file && s->tx_file_path[0] != L'\0') {
		if (!wmsstv_img_load_and_fit_w(s->tx_file_path, s->tx_rgb, spec->width, spec->height, 1)) {
			wmsstv_img_generate_test_card(s->tx_rgb, spec->width, spec->height);
			s->tx_has_file = 0;
		}
	} else {
		wmsstv_img_generate_test_card(s->tx_rgb, spec->width, spec->height);
	}
	wmsstv_img_apply_overlay(s->tx_rgb, spec->width, spec->height, &s->overlay);
	s->tx_mode = spec->id;
	s->tx_w = spec->width;
	s->tx_h = spec->height;
	return 1;
}

extern "C" int wmsstv_sstv_session_load_tx_image_w(
	wmsstv_sstv_session_t *s, const wchar_t *path, wmsstv_sstv_mode_id_t mode)
{
	const wmsstv_sstv_mode_spec_t *spec;
	uint8_t *tmp;
	int ok;
	if (!s || !path || !path[0]) return 0;
	spec = wmsstv_sstv_get_mode_spec(mode);
	if (!spec) spec = wmsstv_sstv_get_mode_spec(WMSSTV_MODE_MARTIN_M1);
	tmp = (uint8_t *)malloc((size_t)spec->width * (size_t)spec->height * 3U);
	if (!tmp) return 0;
	ok = wmsstv_img_load_and_fit_w(path, tmp, spec->width, spec->height, 1);
	if (!ok) {
		free(tmp);
		return 0;
	}
	EnterCriticalSection(&s->cs);
	wcsncpy(s->tx_file_path, path, MAX_PATH - 1);
	s->tx_file_path[MAX_PATH - 1] = L'\0';
	s->tx_has_file = 1;
	memcpy(s->tx_rgb, tmp, (size_t)spec->width * (size_t)spec->height * 3U);
	wmsstv_img_apply_overlay(s->tx_rgb, spec->width, spec->height, &s->overlay);
	s->tx_mode = spec->id;
	s->tx_w = spec->width;
	s->tx_h = spec->height;
	LeaveCriticalSection(&s->cs);
	free(tmp);
	return 1;
}

extern "C" int wmsstv_sstv_session_prepare_test_card(wmsstv_sstv_session_t *s, wmsstv_sstv_mode_id_t mode)
{
	int ok;
	if (!s) return 0;
	EnterCriticalSection(&s->cs);
	s->tx_has_file = 0;
	s->tx_file_path[0] = L'\0';
	ok = rebuild_tx_locked(s, mode);
	LeaveCriticalSection(&s->cs);
	return ok;
}

extern "C" int wmsstv_sstv_session_rebuild_tx_preview(wmsstv_sstv_session_t *s, wmsstv_sstv_mode_id_t mode)
{
	int ok;
	if (!s) return 0;
	EnterCriticalSection(&s->cs);
	ok = rebuild_tx_locked(s, mode);
	LeaveCriticalSection(&s->cs);
	return ok;
}

static DWORD WINAPI session_worker_proc(LPVOID param)
{
	wmsstv_sstv_session_t *s = (wmsstv_sstv_session_t *)param;
	DWORD last_status_tick = GetTickCount();

	if (s->state == WMSSTV_SESS_RX) {
		while (!s->stop_flag) {
			uint32_t got;
			if (InterlockedExchange((LPLONG)&s->resync_req, 0) != 0) {
				wmsstv_sstv_mode_id_t fm;
				EnterCriticalSection(&s->cs);
				fm = s->forced_mode;
				LeaveCriticalSection(&s->cs);
				wmsstv_sstv_rx_force_mode(s->rx, fm);
			}
			got = wmsstv_audio_read_rx(s->audio, s->pcm_tmp, SSTV_SESS_PCM_BLK);
			if (got == 0U) {
				WaitForSingleObject(s->stop_event, 15);
				continue;
			}
			wmsstv_sstv_rx_feed(s->rx, s->pcm_tmp, (int32_t)got);
			s->spec_accum += got;
			if (s->spec_accum >= 768U && got >= SSTV_SESS_FFT_N) {
				compute_spectrum_row(s, s->pcm_tmp, SSTV_SESS_SR);
				s->spec_accum = 0U;
			}
			if (GetTickCount() - last_status_tick >= 200U) {
				wmsstv_audio_stats_t ast;
				int16_t pk = wmsstv_audio_consume_peak(s->audio);
				wmsstv_audio_get_stats(s->audio, &ast);
				EnterCriticalSection(&s->cs);
				s->peak_level = pk;
				s->clipped = (pk >= WMSSTV_AUDIO_CLIP_THRESH) ? 1 : 0;
				s->rx_overruns = ast.rx_overrun_samples;
				LeaveCriticalSection(&s->cs);
				wmsstv_power_lock_pulse();
				if (s->notify_hwnd != NULL) {
					PostMessage(s->notify_hwnd, WM_APP_SSTV_STATUS, (WPARAM)WMSSTV_SESS_RX, 0);
				}
				last_status_tick = GetTickCount();
			}
		}
	} else if (s->state == WMSSTV_SESS_TX) {
		uint64_t total_samp = wmsstv_sstv_tx_total_samples(s->tx);
		uint64_t sent_samp = 0;
		int32_t n;
		if (total_samp == 0) total_samp = 1;
		while (!s->stop_flag) {
			n = wmsstv_sstv_tx_generate(s->tx, s->pcm_tmp, SSTV_SESS_PCM_BLK);
			if (n <= 0) break;
			{
				int32_t off = 0;
				while (off < n && !s->stop_flag) {
					uint32_t w = wmsstv_audio_write_tx(s->audio, s->pcm_tmp + off, (uint32_t)(n - off));
					off += (int32_t)w;
					if (off < n) WaitForSingleObject(s->stop_event, 15);
				}
			}
			sent_samp += (uint64_t)n;
			s->spec_accum += (uint32_t)n;
			if (s->spec_accum >= 768U && n >= SSTV_SESS_FFT_N) {
				compute_spectrum_row(s, s->pcm_tmp, SSTV_SESS_SR);
				s->spec_accum = 0U;
			}
			if (GetTickCount() - last_status_tick >= 200U) {
				uint32_t pct = (uint32_t)((sent_samp * 100U) / total_samp);
				if (pct > 100U) pct = 100U;
				EnterCriticalSection(&s->cs);
				s->tx_progress_pct = (uint16_t)pct;
				LeaveCriticalSection(&s->cs);
				wmsstv_power_lock_pulse();
				if (s->notify_hwnd != NULL) {
					PostMessage(s->notify_hwnd, WM_APP_SSTV_STATUS, (WPARAM)WMSSTV_SESS_TX, (LPARAM)pct);
				}
				last_status_tick = GetTickCount();
			}
		}
		if (!s->stop_flag) {
			/* Drain remaining waveOut buffers (~500 ms) */
			int wait_i;
			for (wait_i = 0; wait_i < 20 && !s->stop_flag; ++wait_i) {
				WaitForSingleObject(s->stop_event, 25);
			}
			EnterCriticalSection(&s->cs);
			s->tx_progress_pct = 100;
			LeaveCriticalSection(&s->cs);
		}
		if (s->ptt_cb != NULL) s->ptt_cb(s->ptt_ud, 0);
		wmsstv_audio_stop(s->audio);
		wmsstv_power_lock_release();
		EnterCriticalSection(&s->cs);
		s->state = WMSSTV_SESS_IDLE;
		LeaveCriticalSection(&s->cs);
		if (s->notify_hwnd != NULL) {
			PostMessage(s->notify_hwnd, WM_APP_SSTV_STATUS, (WPARAM)WMSSTV_SESS_IDLE, (LPARAM)-100);
		}
	}
	return 0;
}

extern "C" void wmsstv_sstv_session_stop(wmsstv_sstv_session_t *s)
{
	if (!s) return;
	InterlockedExchange((LPLONG)&s->stop_flag, 1);
	if (s->stop_event) SetEvent(s->stop_event);
	if (s->worker_thread != NULL) {
		WaitForSingleObject(s->worker_thread, 4000);
		CloseHandle(s->worker_thread);
		s->worker_thread = NULL;
	}
	if (s->ptt_cb != NULL) s->ptt_cb(s->ptt_ud, 0);
	if (s->audio != NULL) wmsstv_audio_stop(s->audio);
	wmsstv_power_lock_release();
	EnterCriticalSection(&s->cs);
	s->state = WMSSTV_SESS_IDLE;
	s->tx_progress_pct = 0;
	LeaveCriticalSection(&s->cs);
}

extern "C" int wmsstv_sstv_session_start_rx(wmsstv_sstv_session_t *s)
{
	DWORD tid = 0;
	if (!s) return 0;
	wmsstv_sstv_session_stop(s);
	InterlockedExchange((LPLONG)&s->stop_flag, 0);
	ResetEvent(s->stop_event);

	wmsstv_sstv_rx_set_adjustments(s->rx, s->manual_freq_hz, s->manual_slant_ppm);
	wmsstv_sstv_rx_set_auto_slant(s->rx, s->auto_slant);
	wmsstv_sstv_rx_force_mode(s->rx, s->forced_mode);

	if (!wmsstv_audio_start_rx(s->audio)) {
		return 0;
	}
	EnterCriticalSection(&s->cs);
	s->state = WMSSTV_SESS_RX;
	s->spec_accum = 0;
	LeaveCriticalSection(&s->cs);
	wmsstv_power_lock_acquire(s->keep_backlight);
	s->worker_thread = CreateThread(NULL, 0, session_worker_proc, s, 0, &tid);
	if (s->worker_thread == NULL) {
		wmsstv_sstv_session_stop(s);
		return 0;
	}
	return 1;
}

extern "C" int wmsstv_sstv_session_start_tx(wmsstv_sstv_session_t *s, wmsstv_sstv_mode_id_t mode)
{
	DWORD tid = 0;
	if (!s) return 0;
	if (mode == WMSSTV_MODE_UNKNOWN) mode = WMSSTV_MODE_MARTIN_M1;
	wmsstv_sstv_session_stop(s);
	InterlockedExchange((LPLONG)&s->stop_flag, 0);
	ResetEvent(s->stop_event);

	EnterCriticalSection(&s->cs);
	rebuild_tx_locked(s, mode);
	s->tx_progress_pct = 0;
	LeaveCriticalSection(&s->cs);

	if (!wmsstv_sstv_tx_start(s->tx, s->tx_mode, s->tx_rgb, s->tx_w, s->tx_h, 26000)) {
		return 0;
	}
	if (s->ptt_cb != NULL) s->ptt_cb(s->ptt_ud, 1);
	if (!wmsstv_audio_start_tx(s->audio)) {
		if (s->ptt_cb != NULL) s->ptt_cb(s->ptt_ud, 0);
		return 0;
	}
	EnterCriticalSection(&s->cs);
	s->state = WMSSTV_SESS_TX;
	s->spec_accum = 0;
	LeaveCriticalSection(&s->cs);
	wmsstv_power_lock_acquire(s->keep_backlight);
	s->worker_thread = CreateThread(NULL, 0, session_worker_proc, s, 0, &tid);
	if (s->worker_thread == NULL) {
		wmsstv_sstv_session_stop(s);
		return 0;
	}
	return 1;
}

extern "C" void wmsstv_sstv_session_resync_rx(wmsstv_sstv_session_t *s)
{
	if (!s) return;
	InterlockedExchange((LPLONG)&s->resync_req, 1);
}

static uint32_t rd_le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t rd_le16(const uint8_t *p)
{
	return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

extern "C" int wmsstv_sstv_session_decode_wav_w(wmsstv_sstv_session_t *s, const wchar_t *wav_path)
{
	HANDLE hFile;
	uint8_t hdr[12], chdr[8], fmt[40];
	DWORD got = 0;
	uint32_t sr = 0, data_bytes = 0;
	uint16_t channels = 0, bits = 0, afmt = 0;
	wmsstv_sstv_rx_t *local_rx = NULL;
	wmsstv_sstv_rx_callbacks_t cb;

	if (!s || !wav_path) return 0;
	wmsstv_sstv_session_stop(s);

	hFile = CreateFileW(wav_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile == INVALID_HANDLE_VALUE) return 0;
	if (!ReadFile(hFile, hdr, 12, &got, NULL) || got != 12 ||
		memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) {
		CloseHandle(hFile);
		return 0;
	}
	while (ReadFile(hFile, chdr, 8, &got, NULL) && got == 8) {
		uint32_t csz = rd_le32(chdr + 4);
		if (memcmp(chdr, "fmt ", 4) == 0 && csz >= 16U) {
			uint32_t to_read = (csz < sizeof(fmt)) ? csz : (uint32_t)sizeof(fmt);
			if (!ReadFile(hFile, fmt, to_read, &got, NULL) || got != to_read) break;
			if (csz > to_read) SetFilePointer(hFile, (LONG)(csz - to_read), NULL, FILE_CURRENT);
			afmt = rd_le16(fmt);
			channels = rd_le16(fmt + 2);
			sr = rd_le32(fmt + 4);
			bits = rd_le16(fmt + 14);
		} else if (memcmp(chdr, "data", 4) == 0) {
			data_bytes = csz;
			break;
		} else {
			SetFilePointer(hFile, (LONG)(csz + (csz & 1U)), NULL, FILE_CURRENT);
		}
	}
	if (afmt != 1 || channels != 1 || bits != 16 || sr < 8000U || sr > 48000U || data_bytes < 2U) {
		CloseHandle(hFile);
		return 0;
	}

	memset(&cb, 0, sizeof(cb));
	cb.on_vis_detected = sess_on_vis;
	cb.on_scanline_ready = sess_on_scanline;
	cb.on_image_complete = sess_on_complete;
	cb.user_data = s;
	local_rx = wmsstv_sstv_rx_create(sr, &cb);
	if (!local_rx) {
		CloseHandle(hFile);
		return 0;
	}
	wmsstv_sstv_rx_set_adjustments(local_rx, s->manual_freq_hz, s->manual_slant_ppm);
	wmsstv_sstv_rx_set_auto_slant(local_rx, s->auto_slant);
	wmsstv_sstv_rx_force_mode(local_rx, s->forced_mode);

	{
		uint32_t rem = data_bytes;
		while (rem >= 2U) {
			DWORD want = (rem > (uint32_t)(SSTV_SESS_PCM_BLK * 2)) ? (DWORD)(SSTV_SESS_PCM_BLK * 2) : (DWORD)rem;
			want &= ~1UL;
			if (!ReadFile(hFile, s->pcm_tmp, want, &got, NULL) || got < 2U) break;
			wmsstv_sstv_rx_feed(local_rx, s->pcm_tmp, (int32_t)(got / 2U));
			rem -= got;
		}
		wmsstv_sstv_rx_flush(local_rx);
	}
	wmsstv_sstv_rx_destroy(local_rx);
	CloseHandle(hFile);
	return (s->rx_lines > 0U) ? 1 : 0;
}

static void wr_le32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v & 0xFFU); p[1] = (uint8_t)((v >> 8) & 0xFFU);
	p[2] = (uint8_t)((v >> 16) & 0xFFU); p[3] = (uint8_t)((v >> 24) & 0xFFU);
}
static void wr_le16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v & 0xFFU); p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

extern "C" int wmsstv_sstv_session_export_tx_wav_w(
	wmsstv_sstv_session_t *s, wmsstv_sstv_mode_id_t mode, const wchar_t *wav_path)
{
	HANDLE hFile;
	uint8_t hdr[44];
	DWORD wr = 0;
	uint32_t data_bytes = 0;
	int32_t n;

	if (!s || !wav_path) return 0;
	if (mode == WMSSTV_MODE_UNKNOWN) mode = WMSSTV_MODE_MARTIN_M1;
	wmsstv_sstv_session_stop(s);

	EnterCriticalSection(&s->cs);
	rebuild_tx_locked(s, mode);
	LeaveCriticalSection(&s->cs);
	if (!wmsstv_sstv_tx_start(s->tx, s->tx_mode, s->tx_rgb, s->tx_w, s->tx_h, 26000)) return 0;

	hFile = CreateFileW(wav_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile == INVALID_HANDLE_VALUE) return 0;
	memset(hdr, 0, sizeof(hdr));
	WriteFile(hFile, hdr, 44, &wr, NULL);
	while ((n = wmsstv_sstv_tx_generate(s->tx, s->pcm_tmp, SSTV_SESS_PCM_BLK)) > 0) {
		DWORD nb = (DWORD)n * 2U;
		if (!WriteFile(hFile, s->pcm_tmp, nb, &wr, NULL) || wr != nb) {
			CloseHandle(hFile);
			return 0;
		}
		data_bytes += nb;
	}
	memcpy(hdr, "RIFF", 4); wr_le32(hdr + 4, 36U + data_bytes);
	memcpy(hdr + 8, "WAVEfmt ", 8); wr_le32(hdr + 16, 16U);
	wr_le16(hdr + 20, 1U); wr_le16(hdr + 22, 1U);
	wr_le32(hdr + 24, SSTV_SESS_SR); wr_le32(hdr + 28, SSTV_SESS_SR * 2U);
	wr_le16(hdr + 32, 2U); wr_le16(hdr + 34, 16U);
	memcpy(hdr + 36, "data", 4); wr_le32(hdr + 40, data_bytes);
	SetFilePointer(hFile, 0, NULL, FILE_BEGIN);
	WriteFile(hFile, hdr, 44, &wr, NULL);
	CloseHandle(hFile);
	return (data_bytes > 0U) ? 1 : 0;
}

extern "C" int wmsstv_sstv_session_save_rx_png_w(wmsstv_sstv_session_t *s, const wchar_t *path_or_null)
{
	wchar_t path[MAX_PATH];
	uint16_t w, h;
	uint8_t *copy;
	const wmsstv_sstv_mode_spec_t *spec;
	int ok;

	if (!s) return 0;
	EnterCriticalSection(&s->cs);
	w = s->rx_w; h = s->rx_h;
	spec = wmsstv_sstv_get_mode_spec(s->active_mode);
	if (w == 0 || h == 0 || !s->rx_rgb) {
		LeaveCriticalSection(&s->cs);
		return 0;
	}
	copy = (uint8_t *)malloc((size_t)w * (size_t)h * 3U);
	if (copy) memcpy(copy, s->rx_rgb, (size_t)w * (size_t)h * 3U);
	LeaveCriticalSection(&s->cs);
	if (!copy) return 0;

	if (path_or_null && path_or_null[0] != L'\0') {
		wcsncpy(path, path_or_null, MAX_PATH - 1);
		path[MAX_PATH - 1] = L'\0';
	} else if (!wmsstv_img_build_saved_path_w(path, MAX_PATH, spec ? spec->short_name : "sstv")) {
		free(copy);
		return 0;
	}
	ok = wmsstv_img_save_png_w(path, copy, w, h);
	free(copy);
	if (ok) {
		EnterCriticalSection(&s->cs);
		wcsncpy(s->last_saved_path, path, MAX_PATH - 1);
		s->last_saved_path[MAX_PATH - 1] = L'\0';
		LeaveCriticalSection(&s->cs);
	}
	return ok;
}

extern "C" void wmsstv_sstv_session_get_snapshot(wmsstv_sstv_session_t *s, wmsstv_session_snapshot_t *out)
{
	wmsstv_sstv_rx_status_t rst;
	if (!s || !out) return;
	memset(out, 0, sizeof(*out));
	memset(&rst, 0, sizeof(rst));
	if (s->rx) wmsstv_sstv_rx_get_status(s->rx, &rst);
	EnterCriticalSection(&s->cs);
	out->state = s->state;
	out->active_mode = (s->state == WMSSTV_SESS_TX) ? s->tx_mode : s->active_mode;
	out->forced_mode = s->forced_mode;
	out->sync_locked = rst.sync_locked;
	out->receiving_image = rst.receiving_image;
	out->rx_width = s->rx_w;
	out->rx_height = s->rx_h;
	out->rx_lines = s->rx_lines;
	out->tx_width = s->tx_w;
	out->tx_height = s->tx_h;
	out->tx_progress_pct = s->tx_progress_pct;
	out->current_freq_hz = rst.current_freq_hz;
	out->estimated_slant_ppm = rst.estimated_slant_ppm;
	out->manual_freq_offset_hz = s->manual_freq_hz;
	out->manual_slant_ppm = s->manual_slant_ppm;
	out->auto_slant = s->auto_slant;
	out->auto_save_png = s->auto_save_png;
	out->keep_backlight = s->keep_backlight;
	out->peak_level = s->peak_level;
	out->clipped = s->clipped;
	out->rx_overruns = s->rx_overruns;
	out->tx_underruns = s->tx_underruns;
	out->images_completed = s->images_completed;
	wcsncpy(out->last_saved_path, s->last_saved_path, MAX_PATH - 1);
	LeaveCriticalSection(&s->cs);
}

extern "C" int wmsstv_sstv_session_copy_spectrum(wmsstv_sstv_session_t *s, uint8_t out_bins[WMSSTV_SPEC_BINS])
{
	int ready;
	if (!s || !out_bins) return 0;
	EnterCriticalSection(&s->cs);
	ready = s->spec_ready;
	if (ready) {
		memcpy(out_bins, s->spec_bins, WMSSTV_SPEC_BINS);
		s->spec_ready = 0;
	}
	LeaveCriticalSection(&s->cs);
	return ready;
}

extern "C" int wmsstv_sstv_session_copy_frame_bgr(
	wmsstv_sstv_session_t *s, int want_tx, uint8_t *dst_bgr_topdown,
	uint16_t max_w, uint16_t max_h, uint16_t *out_w, uint16_t *out_h)
{
	const uint8_t *src;
	uint16_t w, h, x, y;
	uint32_t dst_stride;

	if (!s || !dst_bgr_topdown) return 0;
	EnterCriticalSection(&s->cs);
	src = want_tx ? s->tx_rgb : s->rx_rgb;
	w   = want_tx ? s->tx_w   : s->rx_w;
	h   = want_tx ? s->tx_h   : s->rx_h;
	if (!src || w == 0 || h == 0 || w > max_w || h > max_h) {
		LeaveCriticalSection(&s->cs);
		return 0;
	}
	dst_stride = (((uint32_t)max_w * 3U) + 3U) & ~3U;
	for (y = 0; y < h; ++y) {
		const uint8_t *sr = src + (size_t)y * (size_t)w * 3U;
		uint8_t *dr = dst_bgr_topdown + (size_t)y * (size_t)dst_stride;
		for (x = 0; x < w; ++x) {
			dr[x * 3U + 0] = sr[x * 3U + 2]; /* B */
			dr[x * 3U + 1] = sr[x * 3U + 1]; /* G */
			dr[x * 3U + 2] = sr[x * 3U + 0]; /* R */
		}
	}
	if (out_w) *out_w = w;
	if (out_h) *out_h = h;
	LeaveCriticalSection(&s->cs);
	return 1;
}
