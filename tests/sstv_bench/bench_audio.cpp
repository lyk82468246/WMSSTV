/*
 * tests/sstv_bench/bench_audio.cpp -- SPSC ringbuf stress & audio_engine tests
 *
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "audio/spsc_ringbuf.h"
#include "audio/audio_engine.h"

#define AUDIO_CHECK(cond, msg) \
	do { \
		if (!(cond)) { \
			fprintf(stderr, "[FAIL] %s (%s:%d)\n", (msg), __FILE__, __LINE__); \
			return 1; \
		} \
	} while (0)

struct spsc_stress_ctx_t {
	wmsstv_spsc_ringbuf_t *rb;
	uint32_t               total_samples;
	int                    error_flag;
};

static DWORD WINAPI spsc_producer_thread(LPVOID param)
{
	struct spsc_stress_ctx_t *ctx = (struct spsc_stress_ctx_t *)param;
	int16_t  chunk[256];
	uint32_t sent = 0U;

	while (sent < ctx->total_samples) {
		uint32_t n = 17U + ((sent * 13U) % 239U);
		uint32_t i;
		uint32_t off = 0U;
		if (n > ctx->total_samples - sent) {
			n = ctx->total_samples - sent;
		}
		for (i = 0U; i < n; ++i) {
			chunk[i] = (int16_t)((sent + i) & 0x7FFFU);
		}
		while (off < n) {
			uint32_t w = wmsstv_spsc_write(ctx->rb, chunk + off, n - off);
			if (w == 0U) {
				Sleep(0);
			} else {
				off += w;
			}
		}
		sent += n;
	}
	return 0;
}

int bench_run_audio_tests(void)
{
	/* 1. Multi-threaded SPSC ring buffer stress test (2,000,000 samples) */
	{
		wmsstv_spsc_ringbuf_t rb;
		struct spsc_stress_ctx_t ctx;
		HANDLE   hProd;
		DWORD    tid = 0;
		int16_t  buf[192];
		uint32_t recvd = 0U;

		AUDIO_CHECK(wmsstv_spsc_init(&rb, 1024U) == 1, "spsc_init pow2");
		wmsstv_spsc_destroy(&rb);
		AUDIO_CHECK(wmsstv_spsc_init(&rb, 1000U) == 0, "spsc_init rejects non-pow2");
		AUDIO_CHECK(wmsstv_spsc_init(&rb, 4096U) == 1, "spsc_init 4096");

		ctx.rb            = &rb;
		ctx.total_samples = 2000000U;
		ctx.error_flag    = 0;

		hProd = CreateThread(NULL, 0, spsc_producer_thread, &ctx, 0, &tid);
		AUDIO_CHECK(hProd != NULL, "spsc producer thread created");

		while (recvd < ctx.total_samples) {
			uint32_t r = wmsstv_spsc_read(&rb, buf, 192U);
			uint32_t i;
			if (r == 0U) {
				Sleep(0);
				continue;
			}
			for (i = 0U; i < r; ++i) {
				int16_t expected = (int16_t)((recvd + i) & 0x7FFFU);
				if (buf[i] != expected) {
					fprintf(stderr, "[FAIL] spsc mismatch at %u: got=%d exp=%d\n",
						(unsigned int)(recvd + i), (int)buf[i], (int)expected);
					WaitForSingleObject(hProd, 5000);
					CloseHandle(hProd);
					wmsstv_spsc_destroy(&rb);
					return 1;
				}
			}
			recvd += r;
		}
		WaitForSingleObject(hProd, 5000);
		CloseHandle(hProd);
		AUDIO_CHECK(wmsstv_spsc_available_read(&rb) == 0U, "spsc empty after drain");
		wmsstv_spsc_destroy(&rb);
		printf("[PASS] spsc_ringbuf stress (2,000,000 samples, 0 drops, 0 mismatches)\n");
	}

	/* 2. audio_engine config validation, half-duplex FSM, peak/clip & overrun/underrun */
	{
		wmsstv_audio_config_t cfg;
		wmsstv_audio_engine_t *eng;
		wmsstv_audio_stats_t  st;
		int16_t samples[64];
		int16_t rx_out[64];
		int32_t rx_ppm = 0, tx_ppm = 0;
		int i;

		wmsstv_audio_config_defaults(&cfg);
		AUDIO_CHECK(wmsstv_audio_config_validate(&cfg) == 1, "default audio config valid");
		cfg.sample_rate = 12345U;
		AUDIO_CHECK(wmsstv_audio_config_validate(&cfg) == 0, "reject invalid sample rate");
		cfg.sample_rate = 11025U;
		cfg.buffer_count = 3U;
		AUDIO_CHECK(wmsstv_audio_config_validate(&cfg) == 0, "reject buffer_count < 6");
		cfg.buffer_count = 8U;
		cfg.ring_capacity = 5000U;
		AUDIO_CHECK(wmsstv_audio_config_validate(&cfg) == 0, "reject non-pow2 ring");

		wmsstv_audio_config_defaults(&cfg);
		cfg.virtual_device = 1;
		eng = wmsstv_audio_create(&cfg);
		AUDIO_CHECK(eng != NULL, "audio_engine created (virtual)");
		AUDIO_CHECK(wmsstv_audio_get_state(eng) == WMSSTV_AUDIO_STATE_IDLE, "initial IDLE");

		wmsstv_audio_set_ppm(eng, -125, 80);
		wmsstv_audio_get_ppm(eng, &rx_ppm, &tx_ppm);
		AUDIO_CHECK(rx_ppm == -125 && tx_ppm == 80, "ppm set/get");

		/* Half-duplex transitions: IDLE -> RX -> TX -> RX -> IDLE */
		AUDIO_CHECK(wmsstv_audio_start_rx(eng) == 1, "start_rx");
		AUDIO_CHECK(wmsstv_audio_get_state(eng) == WMSSTV_AUDIO_STATE_RX, "state == RX");

		for (i = 0; i < 64; ++i) { samples[i] = (i == 10) ? 32765 : (int16_t)(i * 200); }
		AUDIO_CHECK(wmsstv_audio_virtual_push_rx(eng, samples, 64U) == 64U, "virtual RX push");
		AUDIO_CHECK(wmsstv_audio_read_rx(eng, rx_out, 64U) == 64U, "read_rx");
		AUDIO_CHECK(rx_out[10] == 32765, "RX sample integrity");
		AUDIO_CHECK(wmsstv_audio_consume_peak(eng) == 32765, "peak meter exact");
		AUDIO_CHECK(wmsstv_audio_consume_peak(eng) == 0, "peak reset after consume");

		AUDIO_CHECK(wmsstv_audio_start_tx(eng) == 1, "RX -> TX half-duplex switch");
		AUDIO_CHECK(wmsstv_audio_get_state(eng) == WMSSTV_AUDIO_STATE_TX, "state == TX");
		AUDIO_CHECK(wmsstv_audio_write_tx(eng, samples, 32U) == 32U, "write_tx");
		AUDIO_CHECK(wmsstv_audio_virtual_pull_tx(eng, rx_out, 64U) == 32U, "virtual TX pull underrun");

		wmsstv_audio_get_stats(eng, &st);
		AUDIO_CHECK(st.clip_count >= 2U, "clip counter tracked");
		AUDIO_CHECK(st.tx_underrun_buffers == 1U, "TX underrun counter tracked");

		wmsstv_audio_stop(eng);
		AUDIO_CHECK(wmsstv_audio_get_state(eng) == WMSSTV_AUDIO_STATE_IDLE, "stop -> IDLE");
		wmsstv_audio_destroy(eng);
		printf("[PASS] audio_engine (validation, half-duplex FSM, peak/clip, underrun)\n");
	}

	return 0;
}
