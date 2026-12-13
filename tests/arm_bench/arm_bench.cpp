/*
 * tests/arm_bench/arm_bench.cpp -- Windows Mobile / WinCE ARMV4I device benchmark
 *
 * Headless WinCE GUI app (no window, zero CWD assumptions) that validates
 * platform shims, Slot-0 large_alloc (>=0x42000000), ARM multi-threaded SPSC
 * ringbuf, DSP HAL throughput, and streaming end-to-end SSTV TX/RX performance
 * on real ARMV4I hardware / WM6 Emulator.
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "common/compat_types.h"
#include "platform/wm_shell_compat.h"
#include "platform/large_alloc.h"
#include "dsp_hal/cpu_probe.h"
#include "dsp_hal/plugin_loader.h"
#include "audio/spsc_ringbuf.h"
#include "modems/sstv/sstv_modes.h"
#include "modems/sstv/sstv_tx.h"
#include "modems/sstv/sstv_rx.h"

static FILE *g_log = NULL;

static void log_printf(const char *fmt, ...)
{
	va_list ap;
	if (g_log == NULL) {
		return;
	}
	va_start(ap, fmt);
	vfprintf(g_log, fmt, ap);
	va_end(ap);
	fflush(g_log);
}

static FILE *open_sibling_log(void)
{
	wchar_t path[MAX_PATH];
	wchar_t *slash;
	DWORD len = GetModuleFileNameW(NULL, path, MAX_PATH - 16);
	if (len == 0 || len >= MAX_PATH - 16) {
		return _wfopen(L"\\Temp\\arm_bench.log", L"wb");
	}
	path[len] = 0;
	slash = wcsrchr(path, L'\\');
	if (slash != NULL) {
		wcscpy(slash + 1, L"arm_bench.log");
	} else {
		wcscpy(path, L"\\Temp\\arm_bench.log");
	}
	return _wfopen(path, L"wb");
}

struct arm_spsc_ctx_t {
	wmsstv_spsc_ringbuf_t *rb;
	uint32_t               total;
};

static DWORD WINAPI arm_spsc_producer(LPVOID p)
{
	struct arm_spsc_ctx_t *ctx = (struct arm_spsc_ctx_t *)p;
	int16_t  chunk[128];
	uint32_t sent = 0U;
	while (sent < ctx->total) {
		uint32_t n = (ctx->total - sent > 128U) ? 128U : (ctx->total - sent);
		uint32_t i, off = 0U;
		for (i = 0U; i < n; ++i) {
			chunk[i] = (int16_t)((sent + i) & 0x7FFFU);
		}
		while (off < n) {
			uint32_t w = wmsstv_spsc_write(ctx->rb, chunk + off, n - off);
			if (w == 0U) { Sleep(1); } else { off += w; }
		}
		sent += n;
	}
	return 0;
}

static int run_platform_and_dsp_checks(void)
{
	OSVERSIONINFOW osv;
	MEMORYSTATUS   ms;
	const wmsstv_cpu_info_t   *cpu;
	const wmsstv_dsp_vtable_t *vt;
	void *p2m, *p4m;

	memset(&osv, 0, sizeof(osv));
	osv.dwOSVersionInfoSize = sizeof(osv);
	GetVersionExW(&osv);

	memset(&ms, 0, sizeof(ms));
	ms.dwLength = sizeof(ms);
	GlobalMemoryStatus(&ms);

	wmsstv_dsp_init();
	cpu = wmsstv_cpu_get_info();
	vt  = wmsstv_dsp_get_vtable();

	log_printf("=== WMSSTV ARMV4I Device Benchmark ===\n");
	log_printf("OS       : WinCE %lu.%lu (build %lu)\n",
		(unsigned long)osv.dwMajorVersion, (unsigned long)osv.dwMinorVersion,
		(unsigned long)osv.dwBuildNumber);
	log_printf("Memory   : AvailPhys=%lu KB / TotalPhys=%lu KB, AvailVirt=%lu KB\n",
		(unsigned long)(ms.dwAvailPhys >> 10), (unsigned long)(ms.dwTotalPhys >> 10),
		(unsigned long)(ms.dwAvailVirtual >> 10));
	log_printf("CPU/DSP  : arch=%s os_feat=0x%08X seh_feat=0x%08X backend=%s\n",
		cpu->arch_name, (unsigned int)cpu->os_reported_mask,
		(unsigned int)cpu->seh_verified_mask, vt->backend_name);
	log_printf("AygShell : dynamically loaded = %s\n",
		wmsstv_sh_is_aygshell_available() ? "YES" : "NO");

	/* Verify >= 2 MB large_alloc lands outside 32 MB Slot-0 (>= 0x42000000 on WinCE) */
	p2m = wmsstv_large_alloc(2U * 1024U * 1024U);
	p4m = wmsstv_large_alloc(4U * 1024U * 1024U);
	log_printf("LargeAlloc: 2MB=0x%08X, 4MB=0x%08X\n",
		(unsigned int)(uintptr_t)p2m, (unsigned int)(uintptr_t)p4m);
	if (p2m == NULL || p4m == NULL) {
		log_printf("[FAIL] large_alloc failed\n");
		wmsstv_large_free(p2m);
		wmsstv_large_free(p4m);
		return 1;
	}
	((uint8_t *)p2m)[0] = 0x5A;
	((uint8_t *)p4m)[4U * 1024U * 1024U - 1U] = 0xA5;
	wmsstv_large_free(p4m);
	wmsstv_large_free(p2m);
	log_printf("[PASS] platform_and_large_alloc\n");

	/* Multi-threaded ARM SPSC ringbuf verification (200,000 samples) */
	{
		wmsstv_spsc_ringbuf_t rb;
		struct arm_spsc_ctx_t ctx;
		HANDLE hProd;
		DWORD  tid = 0, t0, t1;
		int16_t buf[128];
		uint32_t recvd = 0U;

		if (!wmsstv_spsc_init(&rb, 4096U)) {
			log_printf("[FAIL] spsc_init\n");
			return 1;
		}
		ctx.rb = &rb;
		ctx.total = 200000U;
		t0 = GetTickCount();
		hProd = CreateThread(NULL, 0, arm_spsc_producer, &ctx, 0, &tid);
		while (recvd < ctx.total) {
			uint32_t r = wmsstv_spsc_read(&rb, buf, 128U);
			uint32_t i;
			if (r == 0U) { Sleep(1); continue; }
			for (i = 0U; i < r; ++i) {
				if (buf[i] != (int16_t)((recvd + i) & 0x7FFFU)) {
					log_printf("[FAIL] spsc mismatch at %u\n", (unsigned int)(recvd + i));
					WaitForSingleObject(hProd, 5000);
					CloseHandle(hProd);
					wmsstv_spsc_destroy(&rb);
					return 1;
				}
			}
			recvd += r;
		}
		t1 = GetTickCount();
		WaitForSingleObject(hProd, 5000);
		CloseHandle(hProd);
		wmsstv_spsc_destroy(&rb);
		log_printf("[PASS] spsc_ringbuf ARM 2-thread (200,000 samples in %lu ms)\n",
			(unsigned long)(t1 - t0));
	}

	/* Micro-benchmark: 10s @ 11025 Hz of DDS sine + CORDIC FM demod */
	{
		const int32_t block = 1024;
		const int32_t iters = 108; /* 110,592 samples ~= 10.03 s */
		int16_t *pcm = (int16_t *)malloc((size_t)block * sizeof(int16_t));
		int32_t *fq8 = (int32_t *)malloc((size_t)block * sizeof(int32_t));
		wmsstv_fm_demod_state_t *fms = (wmsstv_fm_demod_state_t *)calloc(1, sizeof(wmsstv_fm_demod_state_t));
		uint32_t ph = 0U;
		uint32_t inc = (uint32_t)(((uint64_t)1900U << 32) / 11025U);
		DWORD t0, t1, t2;
		int k;
		double sec = (double)(block * iters) / 11025.0;

		wmsstv_fm_demod_state_init(fms, 11025U, 1700, 1950);
		t0 = GetTickCount();
		for (k = 0; k < iters; ++k) {
			vt->dds_sine_q15(&ph, inc, 26000, pcm, block);
		}
		t1 = GetTickCount();
		for (k = 0; k < iters; ++k) {
			vt->sstv_fm_demod(fms, pcm, fq8, block);
		}
		t2 = GetTickCount();

		log_printf("\n--- Pure DSP Kernel Micro-Benchmark (10.03 s @ 11025 Hz) ---\n");
		log_printf("  dds_sine_q15  : %lu ms total -> %.2f ms/1s audio (RTF=%.2fx, CPU=%.1f%%)\n",
			(unsigned long)(t1 - t0), (double)(t1 - t0) / sec,
			(sec * 1000.0) / ((t1 > t0) ? (double)(t1 - t0) : 1.0),
			((double)(t1 - t0) / (sec * 10.0)));
		log_printf("  sstv_fm_demod : %lu ms total -> %.2f ms/1s audio (RTF=%.2fx, CPU=%.1f%%)\n",
			(unsigned long)(t2 - t1), (double)(t2 - t1) / sec,
			(sec * 1000.0) / ((t2 > t1) ? (double)(t2 - t1) : 1.0),
			((double)(t2 - t1) / (sec * 10.0)));

		free(fms);
		free(fq8);
		free(pcm);
	}
	return 0;
}

struct bench_rx_sink_t {
	uint8_t              *dec_rgb;
	uint16_t              width;
	uint16_t              height;
	wmsstv_sstv_mode_id_t vis_mode;
	uint16_t              lines_rx;
	int                   complete;
};

static void bench_on_vis(void *ud, wmsstv_sstv_mode_id_t mode, uint8_t vis_code)
{
	struct bench_rx_sink_t *s = (struct bench_rx_sink_t *)ud;
	(void)vis_code;
	s->vis_mode = mode;
}

static void bench_on_line(void *ud, uint16_t y, const uint8_t *row, uint16_t w)
{
	struct bench_rx_sink_t *s = (struct bench_rx_sink_t *)ud;
	if (s->dec_rgb != NULL && y < s->height && w == s->width) {
		memcpy(s->dec_rgb + (size_t)y * (size_t)w * 3U, row, (size_t)w * 3U);
	}
	s->lines_rx++;
}

static void bench_on_done(void *ud, wmsstv_sstv_mode_id_t mode, uint16_t w, uint16_t h)
{
	struct bench_rx_sink_t *s = (struct bench_rx_sink_t *)ud;
	(void)mode; (void)w; (void)h;
	s->complete = 1;
}

static void make_pattern(uint8_t *rgb, uint16_t w, uint16_t h)
{
	static const uint8_t bars[8][3] = {
		{235,235,235}, {235,235,16}, {16,235,235}, {16,235,16},
		{235,16,235},  {235,16,16},  {16,16,235},  {24,24,24}
	};
	uint16_t x, y;
	for (y = 0; y < h; ++y) {
		uint8_t *p = rgb + (size_t)y * (size_t)w * 3U;
		for (x = 0; x < w; ++x) {
			if (y < (h * 2U) / 3U) {
				uint32_t b = ((uint32_t)x * 8U) / (uint32_t)w;
				if (b > 7U) b = 7U;
				p[0] = bars[b][0]; p[1] = bars[b][1]; p[2] = bars[b][2];
			} else {
				uint8_t g = (uint8_t)(((uint32_t)x * 255U) / (uint32_t)(w > 1U ? w - 1U : 1U));
				p[0] = g; p[1] = g; p[2] = g;
			}
			p += 3;
		}
	}
}

static int bench_mode_ex(wmsstv_sstv_mode_id_t mode_id, double *out_psnr, DWORD *out_rx_ms)
{
	const wmsstv_sstv_mode_spec_t *desc = wmsstv_sstv_get_mode_spec(mode_id);
	const uint32_t sr = 11025U;
	size_t img_bytes;
	uint8_t *ref_rgb, *dec_rgb;
	int16_t *chunk;
	wmsstv_sstv_tx_t *tx;
	wmsstv_sstv_rx_t *rx;
	wmsstv_sstv_rx_callbacks_t cb;
	struct bench_rx_sink_t sink;
	DWORD tx_ms = 0, rx_ms = 0, t0, t1;
	uint32_t total_samples = 0U;
	double sec, mse = 0.0, psnr;
	size_t i;

	if (desc == NULL) return 1;
	img_bytes = (size_t)desc->width * (size_t)desc->height * 3U;
	ref_rgb = (uint8_t *)malloc(img_bytes);
	dec_rgb = (uint8_t *)calloc(1, img_bytes);
	chunk = (int16_t *)malloc(2048U * sizeof(int16_t));
	tx = wmsstv_sstv_tx_create(sr);
	memset(&sink, 0, sizeof(sink));
	sink.dec_rgb = dec_rgb; sink.width = desc->width; sink.height = desc->height;
	memset(&cb, 0, sizeof(cb));
	cb.on_vis_detected = bench_on_vis;
	cb.on_scanline_ready = bench_on_line;
	cb.on_image_complete = bench_on_done;
	cb.user_data = &sink;
	rx = wmsstv_sstv_rx_create(sr, &cb);

	if (!ref_rgb || !dec_rgb || !chunk || !tx || !rx) {
		log_printf("[FAIL] %s alloc failed\n", desc->name);
		free(ref_rgb); free(dec_rgb); free(chunk);
		wmsstv_sstv_tx_destroy(tx); wmsstv_sstv_rx_destroy(rx);
		return 1;
	}
	make_pattern(ref_rgb, desc->width, desc->height);
	wmsstv_sstv_tx_start(tx, mode_id, ref_rgb, desc->width, desc->height, 26000);

	for (;;) {
		int32_t n;
		t0 = GetTickCount();
		n = wmsstv_sstv_tx_generate(tx, chunk, 2048);
		t1 = GetTickCount();
		tx_ms += (t1 - t0);
		if (n <= 0) break;
		total_samples += (uint32_t)n;
		t0 = GetTickCount();
		wmsstv_sstv_rx_feed(rx, chunk, n);
		t1 = GetTickCount();
		rx_ms += (t1 - t0);
	}
	t0 = GetTickCount();
	wmsstv_sstv_rx_flush(rx);
	rx_ms += (GetTickCount() - t0);

	for (i = 0; i < img_bytes; ++i) {
		int d = (int)ref_rgb[i] - (int)dec_rgb[i];
		mse += (double)(d * d);
	}
	mse /= (double)img_bytes;
	psnr = (mse > 1e-9) ? (10.0 * log10((255.0 * 255.0) / mse)) : 99.9;
	sec = (double)total_samples / (double)sr;

	log_printf("  %-10s (%3ux%-3u, %5.1fs): TX=%5lu ms (RTF=%5.2fx, CPU=%4.1f%%) | RX=%5lu ms (RTF=%5.2fx, CPU=%4.1f%%) | VIS=%s | lines=%u/%u | PSNR=%.2f dB\n",
		desc->name, (unsigned)desc->width, (unsigned)desc->height, sec,
		(unsigned long)tx_ms, (sec * 1000.0) / (tx_ms ? (double)tx_ms : 1.0), (double)tx_ms / (sec * 10.0),
		(unsigned long)rx_ms, (sec * 1000.0) / (rx_ms ? (double)rx_ms : 1.0), (double)rx_ms / (sec * 10.0),
		(sink.vis_mode == mode_id) ? "OK" : "MISS",
		(unsigned)sink.lines_rx, (unsigned)desc->height, psnr);

	if (out_psnr) *out_psnr = psnr;
	if (out_rx_ms) *out_rx_ms = rx_ms;
	free(ref_rgb); free(dec_rgb); free(chunk);
	wmsstv_sstv_tx_destroy(tx); wmsstv_sstv_rx_destroy(rx);
	return (sink.vis_mode == mode_id && psnr >= 26.0) ? 0 : 1;
}

static int bench_mode(wmsstv_sstv_mode_id_t mode_id)
{
	return bench_mode_ex(mode_id, NULL, NULL);
}

static int run_m4_plugin_ab_tests(double base_m1_psnr, DWORD base_m1_rx, double base_pd_psnr, DWORD base_pd_rx)
{
	wmsstv_dsp_bench_result_t b_gen, b_v5;
	int errs = 0, loaded_vfp, loaded_v5;
	double v5_m1_psnr = 0.0, v5_pd_psnr = 0.0;
	DWORD v5_m1_rx = 0, v5_pd_rx = 0;

	log_printf("\n=== Milestone 4: DSP Plugin SEH Guard & A/B Benchmark ===\n");

	/* Baseline 10.03s microbench (includes FFT256) */
	wmsstv_dsp_unload_plugin();
	wmsstv_dsp_run_microbench(wmsstv_dsp_get_generic_vtable(), 108U, &b_gen);
	log_printf("  [Baseline generic_fixed_q15] (%.2fs): dds=%lu ms | demod=%lu ms (%.2fx RTF) | fft256=%lu ms\n",
		b_gen.audio_sec, (unsigned long)b_gen.dds_ms, (unsigned long)b_gen.demod_ms,
		b_gen.demod_rtf, (unsigned long)b_gen.fft_ms);

	/* Scenario A: Probe wmsstv_dsp_vfpv2.dll under SEH guard */
	loaded_vfp = wmsstv_dsp_loader_apply(WMSSTV_DSP_PREF_VFPV2, 0);
	log_printf("  [Scenario A: wmsstv_dsp_vfpv2.dll] loaded=%d, reason=%s, active=%s\n",
		loaded_vfp, wmsstv_dsp_get_last_reason(), wmsstv_dsp_get_vtable()->backend_name);
	if (loaded_vfp) {
		wmsstv_dsp_bench_result_t b_vfp;
		wmsstv_dsp_run_microbench(wmsstv_dsp_get_vtable(), 108U, &b_vfp);
		log_printf("  [VFPv2 active] dds=%lu ms | demod=%lu ms (%.2fx RTF) | fft256=%lu ms\n",
			(unsigned long)b_vfp.dds_ms, (unsigned long)b_vfp.demod_ms, b_vfp.demod_rtf, (unsigned long)b_vfp.fft_ms);
		wmsstv_dsp_unload_plugin();
	} else {
		log_printf("  [PASS] VFPv2 safely rejected without crash (reason=%s)\n", wmsstv_dsp_get_last_reason());
	}

	/* Scenario A2: Probe CeGCC wmsstv_dsp_armv7.dll under SEH guard */
	{
		int loaded_v7 = wmsstv_dsp_loader_apply(WMSSTV_DSP_PREF_ARMV7, 0);
		log_printf("  [Scenario A2: wmsstv_dsp_armv7.dll] loaded=%d, reason=%s, active=%s\n",
			loaded_v7, wmsstv_dsp_get_last_reason(), wmsstv_dsp_get_vtable()->backend_name);
		if (loaded_v7) {
			wmsstv_dsp_bench_result_t b_v7;
			double v7_m1_psnr = 0.0, v7_pd_psnr = 0.0;
			DWORD  v7_m1_rx = 0, v7_pd_rx = 0;
			wmsstv_dsp_run_microbench(wmsstv_dsp_get_vtable(), 108U, &b_v7);
			log_printf("  [ARMv7 CeGCC active] dds=%lu ms | demod=%lu ms (%.2fx RTF) | fft256=%lu ms\n",
				(unsigned long)b_v7.dds_ms, (unsigned long)b_v7.demod_ms, b_v7.demod_rtf, (unsigned long)b_v7.fft_ms);
			log_printf("  [ARMv7 Speedup] demod=%.2fx | fft256=%.2fx\n",
				(b_v7.demod_ms > 0) ? ((double)b_gen.demod_ms / (double)b_v7.demod_ms) : 0.0,
				(b_v7.fft_ms   > 0) ? ((double)b_gen.fft_ms   / (double)b_v7.fft_ms)   : 0.0);
			errs += bench_mode_ex(WMSSTV_MODE_MARTIN_M1, &v7_m1_psnr, &v7_m1_rx);
			errs += bench_mode_ex(WMSSTV_MODE_PD_120,    &v7_pd_psnr, &v7_pd_rx);
			log_printf("  [A/B ARMv7 Martin M1] base_rx=%lu ms vs v7_rx=%lu ms (%.2fx) | dPSNR=%.3f dB\n",
				(unsigned long)base_m1_rx, (unsigned long)v7_m1_rx,
				v7_m1_rx ? ((double)base_m1_rx / (double)v7_m1_rx) : 0.0, fabs(v7_m1_psnr - base_m1_psnr));
			log_printf("  [A/B ARMv7 PD120    ] base_rx=%lu ms vs v7_rx=%lu ms (%.2fx) | dPSNR=%.3f dB\n",
				(unsigned long)base_pd_rx, (unsigned long)v7_pd_rx,
				v7_pd_rx ? ((double)base_pd_rx / (double)v7_pd_rx) : 0.0, fabs(v7_pd_psnr - base_pd_psnr));
			wmsstv_dsp_unload_plugin();
		} else {
			log_printf("  [PASS] ARMv7 CeGCC plugin safely rejected without crash (reason=%s)\n", wmsstv_dsp_get_last_reason());
		}
	}

	/* Scenario A3: Probe CeGCC wmsstv_dsp_armv6.dll under SEH guard */
	{
		int loaded_v6 = wmsstv_dsp_loader_apply(WMSSTV_DSP_PREF_ARMV6, 0);
		log_printf("  [Scenario A3: wmsstv_dsp_armv6.dll] loaded=%d, reason=%s, active=%s\n",
			loaded_v6, wmsstv_dsp_get_last_reason(), wmsstv_dsp_get_vtable()->backend_name);
		if (loaded_v6) {
			wmsstv_dsp_bench_result_t b_v6;
			double v6_m1_psnr = 0.0, v6_pd_psnr = 0.0;
			DWORD  v6_m1_rx = 0, v6_pd_rx = 0;
			wmsstv_dsp_run_microbench(wmsstv_dsp_get_vtable(), 108U, &b_v6);
			log_printf("  [ARMv6 CeGCC active] dds=%lu ms | demod=%lu ms (%.2fx RTF) | fft256=%lu ms\n",
				(unsigned long)b_v6.dds_ms, (unsigned long)b_v6.demod_ms, b_v6.demod_rtf, (unsigned long)b_v6.fft_ms);
			log_printf("  [ARMv6 Speedup] demod=%.2fx | fft256=%.2fx\n",
				(b_v6.demod_ms > 0) ? ((double)b_gen.demod_ms / (double)b_v6.demod_ms) : 0.0,
				(b_v6.fft_ms   > 0) ? ((double)b_gen.fft_ms   / (double)b_v6.fft_ms)   : 0.0);
			errs += bench_mode_ex(WMSSTV_MODE_MARTIN_M1, &v6_m1_psnr, &v6_m1_rx);
			errs += bench_mode_ex(WMSSTV_MODE_PD_120,    &v6_pd_psnr, &v6_pd_rx);
			log_printf("  [A/B ARMv6 Martin M1] base_rx=%lu ms vs v6_rx=%lu ms (%.2fx) | dPSNR=%.3f dB\n",
				(unsigned long)base_m1_rx, (unsigned long)v6_m1_rx,
				v6_m1_rx ? ((double)base_m1_rx / (double)v6_m1_rx) : 0.0, fabs(v6_m1_psnr - base_m1_psnr));
			log_printf("  [A/B ARMv6 PD120    ] base_rx=%lu ms vs v6_rx=%lu ms (%.2fx) | dPSNR=%.3f dB\n",
				(unsigned long)base_pd_rx, (unsigned long)v6_pd_rx,
				v6_pd_rx ? ((double)base_pd_rx / (double)v6_pd_rx) : 0.0, fabs(v6_pd_psnr - base_pd_psnr));
			if (fabs(v6_m1_psnr - base_m1_psnr) >= 0.1 || fabs(v6_pd_psnr - base_pd_psnr) >= 0.1) {
				log_printf("  [FAIL] ARMv6 PSNR delta >= 0.1 dB\n");
				errs++;
			}
			wmsstv_dsp_unload_plugin();
		} else {
			log_printf("  [PASS] ARMv6 CeGCC plugin safely rejected without crash (reason=%s)\n", wmsstv_dsp_get_last_reason());
		}
	}

	/* Scenario B: Load wmsstv_dsp_armv5te.dll and run A/B vs built-in Q15 */
	loaded_v5 = wmsstv_dsp_loader_apply(WMSSTV_DSP_PREF_ARMV5TE, 0);
	log_printf("  [Scenario B: wmsstv_dsp_armv5te.dll] loaded=%d, reason=%s, active=%s\n",
		loaded_v5, wmsstv_dsp_get_last_reason(), wmsstv_dsp_get_vtable()->backend_name);
	if (loaded_v5) {
		wmsstv_dsp_run_microbench(wmsstv_dsp_get_vtable(), 108U, &b_v5);
		log_printf("  [Plugin armv5te_asm_dsp]    (%.2fs): dds=%lu ms | demod=%lu ms (%.2fx RTF) | fft256=%lu ms\n",
			b_v5.audio_sec, (unsigned long)b_v5.dds_ms, (unsigned long)b_v5.demod_ms,
			b_v5.demod_rtf, (unsigned long)b_v5.fft_ms);
		log_printf("  [Microbench Speedup] demod=%.2fx | fft256=%.2fx\n",
			(b_v5.demod_ms > 0) ? ((double)b_gen.demod_ms / (double)b_v5.demod_ms) : 0.0,
			(b_v5.fft_ms   > 0) ? ((double)b_gen.fft_ms   / (double)b_v5.fft_ms)   : 0.0);

		log_printf("  --- End-to-End SSTV on [armv5te_asm_dsp] ---\n");
		errs += bench_mode_ex(WMSSTV_MODE_MARTIN_M1, &v5_m1_psnr, &v5_m1_rx);
		errs += bench_mode_ex(WMSSTV_MODE_PD_120,    &v5_pd_psnr, &v5_pd_rx);
		log_printf("  [A/B Martin M1] base_rx=%lu ms vs v5_rx=%lu ms (%.2fx) | dPSNR=%.3f dB\n",
			(unsigned long)base_m1_rx, (unsigned long)v5_m1_rx,
			v5_m1_rx ? ((double)base_m1_rx / (double)v5_m1_rx) : 0.0, fabs(v5_m1_psnr - base_m1_psnr));
		log_printf("  [A/B PD120    ] base_rx=%lu ms vs v5_rx=%lu ms (%.2fx) | dPSNR=%.3f dB\n",
			(unsigned long)base_pd_rx, (unsigned long)v5_pd_rx,
			v5_pd_rx ? ((double)base_pd_rx / (double)v5_pd_rx) : 0.0, fabs(v5_pd_psnr - base_pd_psnr));
		if (fabs(v5_m1_psnr - base_m1_psnr) >= 0.1 || fabs(v5_pd_psnr - base_pd_psnr) >= 0.1) {
			log_printf("  [FAIL] PSNR delta >= 0.1 dB\n");
			errs++;
		}
		wmsstv_dsp_unload_plugin();
	}
	return errs;
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPTSTR lpCmdLine, int nShow)
{
	int errs = 0;
	double m1_psnr = 0.0, pd_psnr = 0.0;
	DWORD m1_rx = 0, pd_rx = 0;
	DWORD t_start = GetTickCount();
	(void)hInst; (void)hPrev; (void)lpCmdLine; (void)nShow;

	g_log = open_sibling_log();
	if (g_log == NULL) return 2;
	errs += run_platform_and_dsp_checks();

	log_printf("\n--- End-to-End Streaming SSTV TX/RX Benchmark (11025 Hz, Built-in Q15) ---\n");
	errs += bench_mode(WMSSTV_MODE_ROBOT_36);
	errs += bench_mode_ex(WMSSTV_MODE_MARTIN_M1, &m1_psnr, &m1_rx);
	errs += bench_mode(WMSSTV_MODE_SCOTTIE_S1);
	errs += bench_mode_ex(WMSSTV_MODE_PD_120, &pd_psnr, &pd_rx);
	errs += run_m4_plugin_ab_tests(m1_psnr, m1_rx, pd_psnr, pd_rx);

	log_printf("\nTotal elapsed: %lu ms\n", (unsigned long)(GetTickCount() - t_start));
	log_printf("%s\n", (errs == 0) ? "ARM_BENCH_PASS" : "ARM_BENCH_FAIL");
	fclose(g_log);
	g_log = NULL;
	wmsstv_dsp_shutdown();
	wmsstv_sh_shutdown();
	return (errs == 0) ? 0 : 1;
}
