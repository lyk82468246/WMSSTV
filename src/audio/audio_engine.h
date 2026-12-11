/*
 * audio_engine.h -- Dedicated-thread CALLBACK_EVENT real-time audio engine
 *
 * Design rules:
 * - Decoupled from UI message loop via CALLBACK_EVENT + THREAD_PRIORITY_ABOVE_NORMAL thread.
 * - 6..8 rotating WAVEHDR buffers feeding lock-free SPSC ring buffers (zero DSP/UI/alloc in I/O loop).
 * - Strict half-duplex state machine (IDLE / RX / TX): fully closes RX before opening TX and vice versa.
 * - Built-in real-time peak/clip detector, overrun/underrun counters, and PPM trim metadata.
 *
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_AUDIO_ENGINE_H
#define WMSSTV_AUDIO_ENGINE_H

#include "../common/compat_types.h"
#include <windows.h>

#if !WMSSTV_PLATFORM_WINCE
#include <mmsystem.h>
#endif

WMSSTV_EXTERN_C_BEGIN

#define WMSSTV_AUDIO_MIN_BUFFERS  6U
#define WMSSTV_AUDIO_MAX_BUFFERS  8U
#define WMSSTV_AUDIO_CLIP_THRESH  32760

typedef enum wmsstv_audio_state_t {
	WMSSTV_AUDIO_STATE_IDLE = 0,
	WMSSTV_AUDIO_STATE_RX   = 1,
	WMSSTV_AUDIO_STATE_TX   = 2
} wmsstv_audio_state_t;

typedef struct wmsstv_audio_config_t {
	uint32_t sample_rate;    /* 8000, 11025, 16000, or 22050 Hz */
	uint32_t buffer_frames;  /* Samples per WAVEHDR (128..4096, default 512) */
	uint32_t buffer_count;   /* Number of WAVEHDR buffers (6..8, default 8) */
	uint32_t ring_capacity;  /* SPSC ring buffer capacity (power of 2, default 32768) */
	UINT     device_in_id;   /* WAVE_MAPPER by default */
	UINT     device_out_id;  /* WAVE_MAPPER by default */
	int32_t  rx_ppm;         /* Optional RX clock calibration in PPM */
	int32_t  tx_ppm;         /* Optional TX clock calibration in PPM */
	int      virtual_device; /* Non-zero: headless unit-test mode (no waveIn/waveOut open) */
} wmsstv_audio_config_t;

typedef struct wmsstv_audio_stats_t {
	int16_t  peak_level;          /* 0..32767 instantaneous peak since last consume */
	uint32_t clip_count;          /* Cumulative samples with |x| >= 32760 */
	uint32_t rx_overrun_samples;  /* RX samples dropped due to full SPSC ring */
	uint32_t tx_underrun_buffers; /* TX WAVEHDR buffers padded with silence */
	uint64_t total_rx_samples;
	uint64_t total_tx_samples;
} wmsstv_audio_stats_t;

typedef struct wmsstv_audio_engine_t wmsstv_audio_engine_t;

/* Populate default config (11025 Hz, 512 frames, 8 buffers, 32768-sample SPSC ring). */
void wmsstv_audio_config_defaults(wmsstv_audio_config_t *cfg);

/* Validate config parameters. Returns 1 if valid, 0 otherwise. */
int  wmsstv_audio_config_validate(const wmsstv_audio_config_t *cfg);

/* Create and destroy heap-allocated audio engine instance. */
wmsstv_audio_engine_t *wmsstv_audio_create(const wmsstv_audio_config_t *cfg);
void                   wmsstv_audio_destroy(wmsstv_audio_engine_t *eng);

/* Strict half-duplex transitions:
 * start_rx fully closes any active TX before opening waveIn.
 * start_tx fully closes any active RX before opening waveOut.
 * Returns 1 on success, 0 on failure (engine remains cleanly in IDLE). */
int  wmsstv_audio_start_rx(wmsstv_audio_engine_t *eng);
int  wmsstv_audio_start_tx(wmsstv_audio_engine_t *eng);
void wmsstv_audio_stop(wmsstv_audio_engine_t *eng);

/* Query current state and configuration. */
wmsstv_audio_state_t wmsstv_audio_get_state(const wmsstv_audio_engine_t *eng);
uint32_t             wmsstv_audio_get_sample_rate(const wmsstv_audio_engine_t *eng);
void                 wmsstv_audio_set_ppm(wmsstv_audio_engine_t *eng, int32_t rx_ppm, int32_t tx_ppm);
void                 wmsstv_audio_get_ppm(const wmsstv_audio_engine_t *eng, int32_t *out_rx_ppm, int32_t *out_tx_ppm);

/* Lock-free PCM data exchange with SPSC ring buffers. */
uint32_t wmsstv_audio_read_rx(wmsstv_audio_engine_t *eng, int16_t *dst, uint32_t max_samples);
uint32_t wmsstv_audio_write_tx(wmsstv_audio_engine_t *eng, const int16_t *src, uint32_t count);
uint32_t wmsstv_audio_rx_available(const wmsstv_audio_engine_t *eng);
uint32_t wmsstv_audio_tx_free(const wmsstv_audio_engine_t *eng);

/* Headless / virtual-device helper for automated tests: feeds a simulated RX chunk
 * through the exact peak/clip + SPSC push path, or drains a simulated TX chunk. */
uint32_t wmsstv_audio_virtual_push_rx(wmsstv_audio_engine_t *eng, const int16_t *src, uint32_t count);
uint32_t wmsstv_audio_virtual_pull_tx(wmsstv_audio_engine_t *eng, int16_t *dst, uint32_t max_samples);

/* Real-time peak / clip telemetry. */
void    wmsstv_audio_get_stats(const wmsstv_audio_engine_t *eng, wmsstv_audio_stats_t *out_stats);
int16_t wmsstv_audio_consume_peak(wmsstv_audio_engine_t *eng);
void    wmsstv_audio_reset_stats(wmsstv_audio_engine_t *eng);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_AUDIO_ENGINE_H */
