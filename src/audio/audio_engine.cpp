/*
 * audio_engine.cpp -- Dedicated-thread CALLBACK_EVENT real-time audio engine
 *
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#include "audio_engine.h"
#include "spsc_ringbuf.h"
#include "../common/diag_log.h"

#include <stdlib.h>
#include <string.h>

struct wmsstv_audio_engine_t {
	wmsstv_audio_config_t cfg;
	wmsstv_audio_state_t  state;
	CRITICAL_SECTION      ctrl_lock;

	/* Lock-free SPSC rings */
	wmsstv_spsc_ringbuf_t rx_ring;
	wmsstv_spsc_ringbuf_t tx_ring;

	/* WinMM / CoreDLL handles */
	HWAVEIN               hWaveIn;
	HWAVEOUT              hWaveOut;
	HANDLE                hWaveEvent;
	HANDLE                hStopEvent;
	HANDLE                hWorkerThread;

	/* Rotating WAVEHDR pool (heap-allocated, 6..8 buffers) */
	WAVEHDR              *headers;
	int16_t              *pcm_pool;
	uint32_t              buf_count;
	uint32_t              buf_frames;

	/* Atomic / volatile real-time meters */
	volatile LONG         peak_level;
	volatile LONG         clip_count;
	volatile LONG         rx_overrun_samples;
	volatile LONG         tx_underrun_buffers;
	uint64_t              total_rx_samples;
	uint64_t              total_tx_samples;
};

static int is_supported_sample_rate(uint32_t sr)
{
	return (sr == 8000U || sr == 11025U || sr == 16000U || sr == 22050U) ? 1 : 0;
}

static void update_peak_and_clip(wmsstv_audio_engine_t *eng, const int16_t *samples, uint32_t count)
{
	uint32_t i;
	int32_t  local_peak = 0;
	LONG     local_clips = 0;
	LONG     prev_peak;

	for (i = 0; i < count; ++i) {
		int32_t v = (int32_t)samples[i];
		int32_t av = (v < 0) ? -v : v;
		if (av > 32767) {
			av = 32767;
		}
		if (av > local_peak) {
			local_peak = av;
		}
		if (av >= WMSSTV_AUDIO_CLIP_THRESH) {
			local_clips += 1;
		}
	}

	if (local_clips > 0) {
		InterlockedExchangeAdd((LONG *)&eng->clip_count, local_clips);
	}
	/* Monotonic max update until UI consumes peak */
	for (;;) {
		prev_peak = InterlockedCompareExchange((LONG *)&eng->peak_level, 0, 0);
		if (local_peak <= prev_peak) {
			break;
		}
		if (InterlockedCompareExchange((LONG *)&eng->peak_level, (LONG)local_peak, prev_peak) == prev_peak) {
			break;
		}
	}
}

static void fill_waveformat(WAVEFORMATEX *wfx, uint32_t sample_rate)
{
	memset(wfx, 0, sizeof(*wfx));
	wfx->wFormatTag      = WAVE_FORMAT_PCM;
	wfx->nChannels       = 1;
	wfx->nSamplesPerSec  = sample_rate;
	wfx->wBitsPerSample  = 16;
	wfx->nBlockAlign     = (WORD)(wfx->nChannels * (wfx->wBitsPerSample / 8));
	wfx->nAvgBytesPerSec = wfx->nSamplesPerSec * wfx->nBlockAlign;
	wfx->cbSize          = 0;
}

/* =========================================================================
 * Real-Time Worker Threads (zero DSP / zero allocation / zero UI)
 * ========================================================================= */

static DWORD WINAPI rx_worker_proc(LPVOID param)
{
	wmsstv_audio_engine_t *eng = (wmsstv_audio_engine_t *)param;
	HANDLE wait_handles[2];

	wait_handles[0] = eng->hStopEvent;
	wait_handles[1] = eng->hWaveEvent;

	for (;;) {
		DWORD wr = WaitForMultipleObjects(2, wait_handles, FALSE, 100);
		if (wr == WAIT_OBJECT_0) {
			break;
		}
		if (wr == WAIT_OBJECT_0 + 1 || wr == WAIT_TIMEOUT) {
			uint32_t i;
			for (i = 0; i < eng->buf_count; ++i) {
				WAVEHDR *hdr = &eng->headers[i];
				if ((hdr->dwFlags & WHDR_DONE) != 0) {
					uint32_t n_samples = (uint32_t)(hdr->dwBytesRecorded >> 1);
					if (n_samples > 0U) {
						const int16_t *pcm = (const int16_t *)hdr->lpData;
						uint32_t written;
						update_peak_and_clip(eng, pcm, n_samples);
						written = wmsstv_spsc_write(&eng->rx_ring, pcm, n_samples);
						eng->total_rx_samples += written;
						if (written < n_samples) {
							InterlockedExchangeAdd((LONG *)&eng->rx_overrun_samples,
								(LONG)(n_samples - written));
						}
					}
					if (WaitForSingleObject(eng->hStopEvent, 0) == WAIT_OBJECT_0) {
						return 0;
					}
					hdr->dwFlags &= ~WHDR_DONE;
					hdr->dwBytesRecorded = 0;
					waveInAddBuffer(eng->hWaveIn, hdr, sizeof(WAVEHDR));
				}
			}
		}
	}
	return 0;
}

static DWORD WINAPI tx_worker_proc(LPVOID param)
{
	wmsstv_audio_engine_t *eng = (wmsstv_audio_engine_t *)param;
	HANDLE wait_handles[2];

	wait_handles[0] = eng->hStopEvent;
	wait_handles[1] = eng->hWaveEvent;

	for (;;) {
		DWORD wr = WaitForMultipleObjects(2, wait_handles, FALSE, 100);
		if (wr == WAIT_OBJECT_0) {
			break;
		}
		if (wr == WAIT_OBJECT_0 + 1 || wr == WAIT_TIMEOUT) {
			uint32_t i;
			for (i = 0; i < eng->buf_count; ++i) {
				WAVEHDR *hdr = &eng->headers[i];
				if ((hdr->dwFlags & WHDR_DONE) != 0) {
					int16_t *pcm = (int16_t *)hdr->lpData;
					uint32_t got;

					if (WaitForSingleObject(eng->hStopEvent, 0) == WAIT_OBJECT_0) {
						return 0;
					}

					got = wmsstv_spsc_read(&eng->tx_ring, pcm, eng->buf_frames);
					if (got < eng->buf_frames) {
						memset(pcm + got, 0, (size_t)(eng->buf_frames - got) * sizeof(int16_t));
						InterlockedIncrement((LONG *)&eng->tx_underrun_buffers);
					}
					update_peak_and_clip(eng, pcm, eng->buf_frames);
					eng->total_tx_samples += eng->buf_frames;

					hdr->dwFlags &= ~WHDR_DONE;
					hdr->dwBufferLength = eng->buf_frames * sizeof(int16_t);
					waveOutWrite(eng->hWaveOut, hdr, sizeof(WAVEHDR));
				}
			}
		}
	}
	return 0;
}

/* =========================================================================
 * Internal Strict Teardown Helper (caller holds ctrl_lock)
 * ========================================================================= */

static void stop_locked(wmsstv_audio_engine_t *eng)
{
	uint32_t i;

	if (eng->state == WMSSTV_AUDIO_STATE_IDLE) {
		return;
	}

	if (eng->hStopEvent != NULL) {
		SetEvent(eng->hStopEvent);
	}
	if (eng->hWaveEvent != NULL) {
		SetEvent(eng->hWaveEvent);
	}

	if (eng->hWorkerThread != NULL) {
		WaitForSingleObject(eng->hWorkerThread, 3000);
		CloseHandle(eng->hWorkerThread);
		eng->hWorkerThread = NULL;
	}

	if (eng->hWaveIn != NULL) {
		waveInReset(eng->hWaveIn);
		if (eng->headers != NULL) {
			for (i = 0; i < eng->buf_count; ++i) {
				if ((eng->headers[i].dwFlags & WHDR_PREPARED) != 0) {
					waveInUnprepareHeader(eng->hWaveIn, &eng->headers[i], sizeof(WAVEHDR));
				}
			}
		}
		waveInClose(eng->hWaveIn);
		eng->hWaveIn = NULL;
	}

	if (eng->hWaveOut != NULL) {
		waveOutReset(eng->hWaveOut);
		if (eng->headers != NULL) {
			for (i = 0; i < eng->buf_count; ++i) {
				if ((eng->headers[i].dwFlags & WHDR_PREPARED) != 0) {
					waveOutUnprepareHeader(eng->hWaveOut, &eng->headers[i], sizeof(WAVEHDR));
				}
			}
		}
		waveOutClose(eng->hWaveOut);
		eng->hWaveOut = NULL;
	}

	if (eng->headers != NULL) {
		free(eng->headers);
		eng->headers = NULL;
	}
	if (eng->pcm_pool != NULL) {
		free(eng->pcm_pool);
		eng->pcm_pool = NULL;
	}

	if (eng->hStopEvent != NULL) {
		ResetEvent(eng->hStopEvent);
	}
	if (eng->hWaveEvent != NULL) {
		ResetEvent(eng->hWaveEvent);
	}

	eng->state = WMSSTV_AUDIO_STATE_IDLE;
}

/* =========================================================================
 * Public API
 * ========================================================================= */

extern "C" void wmsstv_audio_config_defaults(wmsstv_audio_config_t *cfg)
{
	if (cfg == NULL) {
		return;
	}
	memset(cfg, 0, sizeof(*cfg));
	cfg->sample_rate    = 11025U;
	cfg->buffer_frames  = 512U;
	cfg->buffer_count   = 8U;
	cfg->ring_capacity  = 32768U;
	cfg->device_in_id   = WAVE_MAPPER;
	cfg->device_out_id  = WAVE_MAPPER;
	cfg->rx_ppm         = 0;
	cfg->tx_ppm         = 0;
	cfg->virtual_device = 0;
}

extern "C" int wmsstv_audio_config_validate(const wmsstv_audio_config_t *cfg)
{
	if (cfg == NULL) {
		return 0;
	}
	if (!is_supported_sample_rate(cfg->sample_rate)) {
		return 0;
	}
	if (cfg->buffer_frames < 128U || cfg->buffer_frames > 4096U) {
		return 0;
	}
	if (cfg->buffer_count < WMSSTV_AUDIO_MIN_BUFFERS || cfg->buffer_count > WMSSTV_AUDIO_MAX_BUFFERS) {
		return 0;
	}
	if (!wmsstv_spsc_is_pow2(cfg->ring_capacity) || cfg->ring_capacity < 4096U) {
		return 0;
	}
	if (cfg->rx_ppm < -50000 || cfg->rx_ppm > 50000 || cfg->tx_ppm < -50000 || cfg->tx_ppm > 50000) {
		return 0;
	}
	return 1;
}

extern "C" wmsstv_audio_engine_t *wmsstv_audio_create(const wmsstv_audio_config_t *cfg)
{
	wmsstv_audio_engine_t *eng = NULL;
	wmsstv_audio_config_t  local_cfg;

	if (cfg != NULL) {
		local_cfg = *cfg;
	} else {
		wmsstv_audio_config_defaults(&local_cfg);
	}

	if (!wmsstv_audio_config_validate(&local_cfg)) {
		return NULL;
	}

	eng = (wmsstv_audio_engine_t *)calloc(1, sizeof(wmsstv_audio_engine_t));
	if (eng == NULL) {
		return NULL;
	}

	eng->cfg = local_cfg;
	eng->state = WMSSTV_AUDIO_STATE_IDLE;
	eng->buf_count = local_cfg.buffer_count;
	eng->buf_frames = local_cfg.buffer_frames;
	InitializeCriticalSection(&eng->ctrl_lock);

	if (!wmsstv_spsc_init(&eng->rx_ring, local_cfg.ring_capacity) ||
	    !wmsstv_spsc_init(&eng->tx_ring, local_cfg.ring_capacity)) {
		wmsstv_audio_destroy(eng);
		return NULL;
	}

	eng->hWaveEvent = CreateEvent(NULL, FALSE, FALSE, NULL);
	eng->hStopEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
	if (eng->hWaveEvent == NULL || eng->hStopEvent == NULL) {
		wmsstv_audio_destroy(eng);
		return NULL;
	}

	return eng;
}

extern "C" void wmsstv_audio_destroy(wmsstv_audio_engine_t *eng)
{
	if (eng == NULL) {
		return;
	}
	wmsstv_audio_stop(eng);

	if (eng->hWaveEvent != NULL) {
		CloseHandle(eng->hWaveEvent);
		eng->hWaveEvent = NULL;
	}
	if (eng->hStopEvent != NULL) {
		CloseHandle(eng->hStopEvent);
		eng->hStopEvent = NULL;
	}
	wmsstv_spsc_destroy(&eng->rx_ring);
	wmsstv_spsc_destroy(&eng->tx_ring);
	DeleteCriticalSection(&eng->ctrl_lock);
	free(eng);
}

extern "C" int wmsstv_audio_start_rx(wmsstv_audio_engine_t *eng)
{
	WAVEFORMATEX wfx;
	MMRESULT     mr;
	uint32_t     i;
	DWORD        tid = 0;

	if (eng == NULL) {
		return 0;
	}

	EnterCriticalSection(&eng->ctrl_lock);

	/* Strict half-duplex: fully tear down any active TX/RX first. */
	stop_locked(eng);
	wmsstv_spsc_reset(&eng->rx_ring);

	if (eng->cfg.virtual_device) {
		eng->state = WMSSTV_AUDIO_STATE_RX;
		LeaveCriticalSection(&eng->ctrl_lock);
		return 1;
	}

	if (waveInGetNumDevs() < 1U) {
		LeaveCriticalSection(&eng->ctrl_lock);
		return 0;
	}

	fill_waveformat(&wfx, eng->cfg.sample_rate);
	ResetEvent(eng->hStopEvent);
	ResetEvent(eng->hWaveEvent);

	mr = waveInOpen(&eng->hWaveIn, eng->cfg.device_in_id, &wfx,
		(DWORD_PTR)eng->hWaveEvent, 0, CALLBACK_EVENT);
	if (mr != MMSYSERR_NOERROR) {
		wmsstv_diag_logf("audio", "waveInOpen failed mr=%u sr=%lu", (unsigned)mr, (unsigned long)eng->cfg.sample_rate);
		eng->hWaveIn = NULL;
		LeaveCriticalSection(&eng->ctrl_lock);
		return 0;
	}
	wmsstv_diag_logf("audio", "waveInOpen ok sr=%lu bufs=%u", (unsigned long)eng->cfg.sample_rate, (unsigned)eng->buf_count);

	eng->headers  = (WAVEHDR *)calloc(eng->buf_count, sizeof(WAVEHDR));
	eng->pcm_pool = (int16_t *)calloc((size_t)eng->buf_count * eng->buf_frames, sizeof(int16_t));
	if (eng->headers == NULL || eng->pcm_pool == NULL) {
		eng->state = WMSSTV_AUDIO_STATE_RX;
		stop_locked(eng);
		LeaveCriticalSection(&eng->ctrl_lock);
		return 0;
	}

	for (i = 0; i < eng->buf_count; ++i) {
		WAVEHDR *hdr = &eng->headers[i];
		hdr->lpData = (LPSTR)(eng->pcm_pool + (size_t)i * eng->buf_frames);
		hdr->dwBufferLength = eng->buf_frames * sizeof(int16_t);
		hdr->dwFlags = 0;
		if (waveInPrepareHeader(eng->hWaveIn, hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR ||
		    waveInAddBuffer(eng->hWaveIn, hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
			eng->state = WMSSTV_AUDIO_STATE_RX;
			stop_locked(eng);
			LeaveCriticalSection(&eng->ctrl_lock);
			return 0;
		}
	}

	eng->state = WMSSTV_AUDIO_STATE_RX;
	eng->hWorkerThread = CreateThread(NULL, 0, rx_worker_proc, eng, 0, &tid);
	if (eng->hWorkerThread == NULL) {
		stop_locked(eng);
		LeaveCriticalSection(&eng->ctrl_lock);
		return 0;
	}
	SetThreadPriority(eng->hWorkerThread, THREAD_PRIORITY_ABOVE_NORMAL);

	if (waveInStart(eng->hWaveIn) != MMSYSERR_NOERROR) {
		stop_locked(eng);
		LeaveCriticalSection(&eng->ctrl_lock);
		return 0;
	}

	LeaveCriticalSection(&eng->ctrl_lock);
	return 1;
}

extern "C" int wmsstv_audio_start_tx(wmsstv_audio_engine_t *eng)
{
	WAVEFORMATEX wfx;
	MMRESULT     mr;
	uint32_t     i;
	DWORD        tid = 0;

	if (eng == NULL) {
		return 0;
	}

	EnterCriticalSection(&eng->ctrl_lock);

	/* Strict half-duplex: fully tear down any active RX/TX first. */
	stop_locked(eng);

	if (eng->cfg.virtual_device) {
		eng->state = WMSSTV_AUDIO_STATE_TX;
		LeaveCriticalSection(&eng->ctrl_lock);
		return 1;
	}

	if (waveOutGetNumDevs() < 1U) {
		LeaveCriticalSection(&eng->ctrl_lock);
		return 0;
	}

	fill_waveformat(&wfx, eng->cfg.sample_rate);
	ResetEvent(eng->hStopEvent);
	ResetEvent(eng->hWaveEvent);

	mr = waveOutOpen(&eng->hWaveOut, eng->cfg.device_out_id, &wfx,
		(DWORD_PTR)eng->hWaveEvent, 0, CALLBACK_EVENT);
	if (mr != MMSYSERR_NOERROR) {
		wmsstv_diag_logf("audio", "waveOutOpen failed mr=%u sr=%lu", (unsigned)mr, (unsigned long)eng->cfg.sample_rate);
		eng->hWaveOut = NULL;
		LeaveCriticalSection(&eng->ctrl_lock);
		return 0;
	}
	wmsstv_diag_logf("audio", "waveOutOpen ok sr=%lu bufs=%u", (unsigned long)eng->cfg.sample_rate, (unsigned)eng->buf_count);

	eng->headers  = (WAVEHDR *)calloc(eng->buf_count, sizeof(WAVEHDR));
	eng->pcm_pool = (int16_t *)calloc((size_t)eng->buf_count * eng->buf_frames, sizeof(int16_t));
	if (eng->headers == NULL || eng->pcm_pool == NULL) {
		eng->state = WMSSTV_AUDIO_STATE_TX;
		stop_locked(eng);
		LeaveCriticalSection(&eng->ctrl_lock);
		return 0;
	}

	/* Prepare and pre-queue rotating output buffers from TX ring */
	for (i = 0; i < eng->buf_count; ++i) {
		WAVEHDR *hdr = &eng->headers[i];
		int16_t *pcm = eng->pcm_pool + (size_t)i * eng->buf_frames;
		uint32_t got = wmsstv_spsc_read(&eng->tx_ring, pcm, eng->buf_frames);
		if (got < eng->buf_frames) {
			memset(pcm + got, 0, (size_t)(eng->buf_frames - got) * sizeof(int16_t));
		}
		update_peak_and_clip(eng, pcm, eng->buf_frames);
		eng->total_tx_samples += eng->buf_frames;

		hdr->lpData = (LPSTR)pcm;
		hdr->dwBufferLength = eng->buf_frames * sizeof(int16_t);
		hdr->dwFlags = 0;
		if (waveOutPrepareHeader(eng->hWaveOut, hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR ||
		    waveOutWrite(eng->hWaveOut, hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
			eng->state = WMSSTV_AUDIO_STATE_TX;
			stop_locked(eng);
			LeaveCriticalSection(&eng->ctrl_lock);
			return 0;
		}
	}

	eng->state = WMSSTV_AUDIO_STATE_TX;
	eng->hWorkerThread = CreateThread(NULL, 0, tx_worker_proc, eng, 0, &tid);
	if (eng->hWorkerThread == NULL) {
		stop_locked(eng);
		LeaveCriticalSection(&eng->ctrl_lock);
		return 0;
	}
	SetThreadPriority(eng->hWorkerThread, THREAD_PRIORITY_ABOVE_NORMAL);

	LeaveCriticalSection(&eng->ctrl_lock);
	return 1;
}

extern "C" void wmsstv_audio_stop(wmsstv_audio_engine_t *eng)
{
	if (eng == NULL) {
		return;
	}
	EnterCriticalSection(&eng->ctrl_lock);
	stop_locked(eng);
	LeaveCriticalSection(&eng->ctrl_lock);
}

extern "C" wmsstv_audio_state_t wmsstv_audio_get_state(const wmsstv_audio_engine_t *eng)
{
	if (eng == NULL) {
		return WMSSTV_AUDIO_STATE_IDLE;
	}
	return eng->state;
}

extern "C" uint32_t wmsstv_audio_get_sample_rate(const wmsstv_audio_engine_t *eng)
{
	if (eng == NULL) {
		return 0U;
	}
	return eng->cfg.sample_rate;
}

extern "C" void wmsstv_audio_set_ppm(wmsstv_audio_engine_t *eng, int32_t rx_ppm, int32_t tx_ppm)
{
	if (eng == NULL) {
		return;
	}
	EnterCriticalSection(&eng->ctrl_lock);
	eng->cfg.rx_ppm = rx_ppm;
	eng->cfg.tx_ppm = tx_ppm;
	LeaveCriticalSection(&eng->ctrl_lock);
}

extern "C" void wmsstv_audio_get_ppm(const wmsstv_audio_engine_t *eng, int32_t *out_rx_ppm, int32_t *out_tx_ppm)
{
	if (eng == NULL) {
		return;
	}
	if (out_rx_ppm != NULL) {
		*out_rx_ppm = eng->cfg.rx_ppm;
	}
	if (out_tx_ppm != NULL) {
		*out_tx_ppm = eng->cfg.tx_ppm;
	}
}

extern "C" uint32_t wmsstv_audio_read_rx(wmsstv_audio_engine_t *eng, int16_t *dst, uint32_t max_samples)
{
	if (eng == NULL) {
		return 0U;
	}
	return wmsstv_spsc_read(&eng->rx_ring, dst, max_samples);
}

extern "C" uint32_t wmsstv_audio_write_tx(wmsstv_audio_engine_t *eng, const int16_t *src, uint32_t count)
{
	if (eng == NULL) {
		return 0U;
	}
	return wmsstv_spsc_write(&eng->tx_ring, src, count);
}

extern "C" uint32_t wmsstv_audio_rx_available(const wmsstv_audio_engine_t *eng)
{
	if (eng == NULL) {
		return 0U;
	}
	return wmsstv_spsc_available_read(&eng->rx_ring);
}

extern "C" uint32_t wmsstv_audio_tx_free(const wmsstv_audio_engine_t *eng)
{
	if (eng == NULL) {
		return 0U;
	}
	return wmsstv_spsc_available_write(&eng->tx_ring);
}

extern "C" uint32_t wmsstv_audio_virtual_push_rx(wmsstv_audio_engine_t *eng, const int16_t *src, uint32_t count)
{
	uint32_t written;
	if (eng == NULL || src == NULL || count == 0U || eng->state != WMSSTV_AUDIO_STATE_RX) {
		return 0U;
	}
	update_peak_and_clip(eng, src, count);
	written = wmsstv_spsc_write(&eng->rx_ring, src, count);
	eng->total_rx_samples += written;
	if (written < count) {
		InterlockedExchangeAdd((LONG *)&eng->rx_overrun_samples, (LONG)(count - written));
	}
	return written;
}

extern "C" uint32_t wmsstv_audio_virtual_pull_tx(wmsstv_audio_engine_t *eng, int16_t *dst, uint32_t max_samples)
{
	uint32_t got;
	if (eng == NULL || dst == NULL || max_samples == 0U || eng->state != WMSSTV_AUDIO_STATE_TX) {
		return 0U;
	}
	got = wmsstv_spsc_read(&eng->tx_ring, dst, max_samples);
	if (got < max_samples) {
		memset(dst + got, 0, (size_t)(max_samples - got) * sizeof(int16_t));
		InterlockedIncrement((LONG *)&eng->tx_underrun_buffers);
	}
	update_peak_and_clip(eng, dst, max_samples);
	eng->total_tx_samples += max_samples;
	return got;
}

extern "C" void wmsstv_audio_get_stats(const wmsstv_audio_engine_t *eng, wmsstv_audio_stats_t *out_stats)
{
	if (eng == NULL || out_stats == NULL) {
		return;
	}
	out_stats->peak_level          = (int16_t)InterlockedCompareExchange((LONG *)&eng->peak_level, 0, 0);
	out_stats->clip_count          = (uint32_t)InterlockedCompareExchange((LONG *)&eng->clip_count, 0, 0);
	out_stats->rx_overrun_samples  = (uint32_t)InterlockedCompareExchange((LONG *)&eng->rx_overrun_samples, 0, 0);
	out_stats->tx_underrun_buffers = (uint32_t)InterlockedCompareExchange((LONG *)&eng->tx_underrun_buffers, 0, 0);
	out_stats->total_rx_samples    = eng->total_rx_samples;
	out_stats->total_tx_samples    = eng->total_tx_samples;
}

extern "C" int16_t wmsstv_audio_consume_peak(wmsstv_audio_engine_t *eng)
{
	if (eng == NULL) {
		return 0;
	}
	return (int16_t)InterlockedExchange((LONG *)&eng->peak_level, 0);
}

extern "C" void wmsstv_audio_reset_stats(wmsstv_audio_engine_t *eng)
{
	if (eng == NULL) {
		return;
	}
	InterlockedExchange((LONG *)&eng->peak_level, 0);
	InterlockedExchange((LONG *)&eng->clip_count, 0);
	InterlockedExchange((LONG *)&eng->rx_overrun_samples, 0);
	InterlockedExchange((LONG *)&eng->tx_underrun_buffers, 0);
	eng->total_rx_samples = 0;
	eng->total_tx_samples = 0;
}
