/*
 * tests/sstv_bench/main.cpp -- Win32 x86 host self-test & benchmark harness
 *
 * Verifies Milestone 1 infrastructure:
 *   1. compat_types.h fixed-width types and platform macros
 *   2. large_alloc (< 2 MB heap path and >= 2 MB VirtualAlloc path)
 *   3. wm_shell_compat desktop stub behavior
 *   4. dsp_hal CPU probe, generic fixed-point vtable, and plugin rejection
 *
 * Strictly C++98/03 for Visual Studio 2008 (VC++ 9.0).
 * Part of WMSSTV (GPLv2).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "common/compat_types.h"
#include "common/ini_config.h"
#include "common/i18n.h"
#include "common/diag_log.h"
#include "platform/large_alloc.h"
#include "platform/wm_shell_compat.h"
#include "platform/power_lock.h"
#include "dsp_hal/dsp_abi.h"
#include "dsp_hal/cpu_probe.h"
#include "dsp_hal/plugin_loader.h"
#include "modems/sstv/sstv_image.h"
#include "modems/sstv/sstv_session.h"

extern int bench_run_audio_tests(void);
extern int bench_run_sstv_tests(void);
extern int bench_export_samples(const char *out_dir);

#define BENCH_CHECK(cond, msg) \
	do { \
		if (!(cond)) { \
			fprintf(stderr, "[FAIL] %s (line %d)\n", (msg), __LINE__); \
			return 1; \
		} \
	} while (0)

static int test_compat_types(void)
{
	int8_t   i8  = -128;
	uint8_t  u8  = 255U;
	int16_t  i16 = -32768;
	uint16_t u16 = 65535U;
	int32_t  i32 = -2147483647 - 1;
	uint32_t u32 = 0xFFFFFFFFU;
	int64_t  i64 = INT64_MIN;
	uint64_t u64 = UINT64_MAX;

	BENCH_CHECK(sizeof(i8) == 1 && i8 == INT8_MIN, "int8_t width/min");
	BENCH_CHECK(sizeof(u8) == 1 && u8 == UINT8_MAX, "uint8_t width/max");
	BENCH_CHECK(sizeof(i16) == 2 && i16 == INT16_MIN, "int16_t width/min");
	BENCH_CHECK(sizeof(u16) == 2 && u16 == UINT16_MAX, "uint16_t width/max");
	BENCH_CHECK(sizeof(i32) == 4 && i32 == INT32_MIN, "int32_t width/min");
	BENCH_CHECK(sizeof(u32) == 4 && u32 == UINT32_MAX, "uint32_t width/max");
	BENCH_CHECK(sizeof(i64) == 8 && i64 < 0, "int64_t width/signed");
	BENCH_CHECK(sizeof(u64) == 8 && u64 > 0, "uint64_t width/unsigned");
	BENCH_CHECK(sizeof(uintptr_t) == sizeof(void *), "uintptr_t pointer width");
	BENCH_CHECK(WMSSTV_PLATFORM_WIN32 == 1 && WMSSTV_PLATFORM_WINCE == 0, "Win32 host platform macros");

	printf("[PASS] compat_types\n");
	return 0;
}

static int test_large_alloc(void)
{
	wmsstv_large_alloc_stats_t stats;
	uint8_t *small_buf = NULL;
	uint8_t *large_buf_2m = NULL;
	uint8_t *large_buf_4m = NULL;
	size_t   q_size = 0;
	int      q_virt = -1;
	const size_t sz_small = 64U * 1024U;
	const size_t sz_2m    = 2U * 1024U * 1024U;
	const size_t sz_4m    = 4U * 1024U * 1024U;
	size_t   i;

	/* Zero-size allocation must return NULL */
	BENCH_CHECK(wmsstv_large_alloc(0) == NULL, "zero alloc returns NULL");

	/* Small (< 2 MB) allocation should use heap path */
	small_buf = (uint8_t *)wmsstv_large_alloc(sz_small);
	BENCH_CHECK(small_buf != NULL, "small alloc succeeded");
	BENCH_CHECK(wmsstv_large_alloc_query(small_buf, &q_size, &q_virt) == 1, "small query found");
	BENCH_CHECK(q_size == sz_small && q_virt == 0, "small alloc uses heap path");
	BENCH_CHECK(small_buf[0] == 0 && small_buf[sz_small - 1] == 0, "small alloc zeroed");

	/* Exactly 2 MB allocation must use VirtualAlloc path */
	large_buf_2m = (uint8_t *)wmsstv_large_alloc(sz_2m);
	BENCH_CHECK(large_buf_2m != NULL, "2 MB alloc succeeded");
	BENCH_CHECK(wmsstv_large_alloc_query(large_buf_2m, &q_size, &q_virt) == 1, "2 MB query found");
	BENCH_CHECK(q_size == sz_2m && q_virt == 1, "2 MB alloc uses VirtualAlloc");

	/* 4 MB allocation (e.g. high-res SSTV TX image buffer) */
	large_buf_4m = (uint8_t *)wmsstv_large_alloc(sz_4m);
	BENCH_CHECK(large_buf_4m != NULL, "4 MB alloc succeeded");
	BENCH_CHECK(wmsstv_large_alloc_query(large_buf_4m, &q_size, &q_virt) == 1, "4 MB query found");
	BENCH_CHECK(q_size == sz_4m && q_virt == 1, "4 MB alloc uses VirtualAlloc");

	/* Verify zero-init and read/write across page boundaries */
	for (i = 0; i < sz_4m; i += 4096U) {
		BENCH_CHECK(large_buf_4m[i] == 0, "4 MB page initially zero");
		large_buf_4m[i] = (uint8_t)((i >> 12) & 0xFFU);
	}
	for (i = 0; i < sz_4m; i += 4096U) {
		BENCH_CHECK(large_buf_4m[i] == (uint8_t)((i >> 12) & 0xFFU), "4 MB page pattern verified");
	}

	wmsstv_large_alloc_get_stats(&stats);
	BENCH_CHECK(stats.active_count == 3U, "active_count == 3");
	BENCH_CHECK(stats.virtual_alloc_count == 2U, "virtual_alloc_count == 2");
	BENCH_CHECK(stats.heap_alloc_count == 1U, "heap_alloc_count == 1");
	BENCH_CHECK(stats.active_bytes == (sz_small + sz_2m + sz_4m), "active_bytes exact");

	wmsstv_large_free(large_buf_4m);
	wmsstv_large_free(large_buf_2m);
	wmsstv_large_free(small_buf);
	wmsstv_large_free(NULL);

	wmsstv_large_alloc_get_stats(&stats);
	BENCH_CHECK(stats.active_count == 0U && stats.active_bytes == 0U, "all large_alloc freed cleanly");

	printf("[PASS] large_alloc (threshold=%u bytes)\n", (unsigned int)WMSSTV_LARGE_ALLOC_THRESHOLD);
	return 0;
}

static int test_wm_shell_compat(void)
{
	BENCH_CHECK(wmsstv_sh_is_aygshell_available() == FALSE, "desktop has no aygshell");
	wmsstv_sh_shutdown();
	printf("[PASS] wm_shell_compat\n");
	return 0;
}

static int test_dsp_hal(void)
{
	const wmsstv_cpu_info_t   *cpu = NULL;
	const wmsstv_dsp_vtable_t *vt = NULL;
	int16_t  fir_in[8];
	int16_t  fir_taps[4];
	int16_t  fir_out[5];
	int16_t  tone_1200[256];
	int16_t  mix_i[64];
	int16_t  mix_q[64];
	int16_t  fm_out[64];
	int16_t  prev_i = 0;
	int16_t  prev_q = 0;
	uint32_t phase = 0;
	int32_t  g_1200;
	int32_t  g_1900;
	int32_t  coeff_1200;
	int32_t  coeff_1900;
	int      i;
	const double pi = 3.14159265358979323846;

	wmsstv_dsp_init();
	cpu = wmsstv_cpu_get_info();
	vt = wmsstv_dsp_get_vtable();

	BENCH_CHECK(cpu != NULL && cpu->arch_name[0] != '\0', "cpu info populated");
	BENCH_CHECK(vt != NULL, "dsp vtable non-NULL");
	BENCH_CHECK(vt->abi_version == WMSSTV_DSP_ABI_VERSION, "dsp ABI version matches");
	BENCH_CHECK(vt->struct_size == (uint32_t)sizeof(wmsstv_dsp_vtable_t), "dsp vtable size matches");
	BENCH_CHECK(vt->backend_name != NULL && strcmp(vt->backend_name, "generic_fixed_q15") == 0, "default generic backend active");
	BENCH_CHECK(vt->fir_q15 != NULL && vt->goertzel_q15 != NULL && vt->nco_mix_q15 != NULL &&
	            vt->fm_demod_q15 != NULL && vt->dds_sine_q15 != NULL &&
	            vt->cordic_atan2 != NULL && vt->sstv_fm_demod != NULL, "all dsp pointers non-NULL");

	/* Verify DDS + CORDIC FM demodulator accuracy on 1900 Hz @ 11025 Hz */
	{
		wmsstv_fm_demod_state_t fms;
		int16_t  dds_buf[128];
		int32_t  fq8[128];
		uint32_t dds_ph = 0U;
		uint32_t dds_inc = (uint32_t)(((uint64_t)1900U << 32) / 11025U);
		int32_t  avg_hz = 0;
		wmsstv_fm_demod_state_init(&fms, 11025U, 1700, 1150);
		vt->dds_sine_q15(&dds_ph, dds_inc, 26000, dds_buf, 128);
		vt->sstv_fm_demod(&fms, dds_buf, fq8, 128);
		for (i = 48; i < 112; ++i) {
			avg_hz += (fq8[i] >> 8);
		}
		avg_hz /= 64;
		BENCH_CHECK(avg_hz >= 1898 && avg_hz <= 1902, "DDS + CORDIC FM demod tracks 1900 Hz within +/-2 Hz");
	}

	/* 1. FIR identity/averaging check */
	for (i = 0; i < 8; ++i) {
		fir_in[i] = 16000;
	}
	for (i = 0; i < 4; ++i) {
		fir_taps[i] = 8192; /* 0.25 in Q15 -> sum = 1.0 */
	}
	vt->fir_q15(fir_in, fir_taps, 4, fir_out, 5);
	for (i = 0; i < 5; ++i) {
		BENCH_CHECK(fir_out[i] >= 15998 && fir_out[i] <= 16002, "FIR DC unity gain");
	}

	/* 2. Goertzel tone selectivity: 1200 Hz SSTV sync vs 1900 Hz leader @ 11025 Hz */
	for (i = 0; i < 256; ++i) {
		double s = sin(2.0 * pi * 1200.0 * (double)i / 11025.0);
		tone_1200[i] = (int16_t)(s * 20000.0);
	}
	coeff_1200 = (int32_t)(2.0 * cos(2.0 * pi * 1200.0 / 11025.0) * 16384.0 + 0.5);
	coeff_1900 = (int32_t)(2.0 * cos(2.0 * pi * 1900.0 / 11025.0) * 16384.0 + 0.5);
	g_1200 = vt->goertzel_q15(tone_1200, 256, coeff_1200);
	g_1900 = vt->goertzel_q15(tone_1200, 256, coeff_1900);
	BENCH_CHECK(g_1200 > g_1900 * 20, "Goertzel 1200 Hz strongly exceeds 1900 Hz");

	/* 3. NCO mixer + FM discriminator smoke test */
	vt->nco_mix_q15(tone_1200, 64, &phase, (uint32_t)(1200.0 / 11025.0 * 4294967296.0), mix_i, mix_q);
	BENCH_CHECK(phase != 0U, "NCO phase accumulator advanced");
	vt->fm_demod_q15(mix_i, mix_q, 64, &prev_i, &prev_q, fm_out);

	/* 4. Missing plugin DLL must fail gracefully and keep generic vtable */
	BENCH_CHECK(wmsstv_dsp_try_load_plugin(L"nonexistent_wmsstv_dsp_plugin.dll") == 0, "missing plugin rejected");
	BENCH_CHECK(wmsstv_dsp_get_vtable()->fir_q15 == wmsstv_dsp_get_generic_vtable()->fir_q15, "generic vtable preserved");

	printf("[PASS] dsp_hal (arch=%s, feat=0x%08X, backend=%s, g1200=%ld, g1900=%ld)\n",
		cpu->arch_name,
		(unsigned int)cpu->features,
		vt->backend_name,
		(long)g_1200,
		(long)g_1900);

	wmsstv_dsp_shutdown();
	return 0;
}

static int test_m3_image_power_session(void)
{
	wmsstv_large_alloc_stats_t s0, s1;
	uint8_t *big_img, *scaled;
	wmsstv_overlay_cfg_t ocfg;
	wchar_t tmp_dir[MAX_PATH], png_path[MAX_PATH], wav_path[MAX_PATH];
	wmsstv_sstv_session_t *sess;
	wmsstv_session_snapshot_t sn;
	size_t i, diff_px = 0;

	/* 1. Power lock lifecycle */
	wmsstv_power_lock_acquire(1);
	BENCH_CHECK(wmsstv_power_lock_is_active() == 1, "power_lock active");
	wmsstv_power_lock_pulse();
	wmsstv_power_lock_release();
	BENCH_CHECK(wmsstv_power_lock_is_active() == 0, "power_lock released");

	/* 2. Large (>3 MB) PNG save + large_alloc load_and_fit + immediate release */
	GetTempPathW(MAX_PATH - 40, tmp_dir);
	_snwprintf(png_path, MAX_PATH - 1, L"%swmsstv_test_big.png", tmp_dir);
	png_path[MAX_PATH - 1] = L'\0';
	_snwprintf(wav_path, MAX_PATH - 1, L"%swmsstv_test_sess.wav", tmp_dir);
	wav_path[MAX_PATH - 1] = L'\0';

	big_img = (uint8_t *)wmsstv_large_alloc(1200U * 900U * 3U);
	scaled  = (uint8_t *)malloc(320U * 256U * 3U);
	BENCH_CHECK(big_img != NULL && scaled != NULL, "alloc big_img + scaled");
	wmsstv_img_generate_test_card(big_img, 1200, 900);
	BENCH_CHECK(wmsstv_img_save_png_w(png_path, big_img, 1200, 900) == 1, "save 1200x900 png");
	wmsstv_large_free(big_img);

	wmsstv_large_alloc_get_stats(&s0);
	BENCH_CHECK(wmsstv_img_load_and_fit_w(png_path, scaled, 320, 256, 1) == 1, "load_and_fit 1200x900->320x256");
	wmsstv_large_alloc_get_stats(&s1);
	BENCH_CHECK(s1.active_count == 0, "source image buffer freed immediately");
	BENCH_CHECK(s1.total_virtual_allocs > s0.total_virtual_allocs, "stb_image used VirtualAlloc >= 2MB");

	/* 3. Callsign overlay visibly modifies frame */
	{
		uint8_t *before = (uint8_t *)malloc(320U * 256U * 3U);
		BENCH_CHECK(before != NULL, "alloc before");
		memcpy(before, scaled, 320U * 256U * 3U);
		wmsstv_overlay_defaults(&ocfg);
		strncpy(ocfg.callsign, "BG7TEST", WMSSTV_OVERLAY_MAX_TEXT - 1);
		wmsstv_img_apply_overlay(scaled, 320, 256, &ocfg);
		for (i = 0; i < 320U * 256U * 3U; ++i) {
			if (scaled[i] != before[i]) diff_px++;
		}
		free(before);
		BENCH_CHECK(diff_px > 5000U, "overlay visibly rendered onto image");
	}
	free(scaled);
	DeleteFileW(png_path);

	/* 4. Session offline TX WAV export + RX WAV decode roundtrip */
	wmsstv_dsp_init();
	sess = wmsstv_sstv_session_create(NULL, NULL, NULL);
	BENCH_CHECK(sess != NULL, "session create");
	wmsstv_sstv_session_set_options(sess, 0, 0);
	BENCH_CHECK(wmsstv_sstv_session_export_tx_wav_w(sess, WMSSTV_MODE_ROBOT_36, wav_path) == 1, "session export wav");
	BENCH_CHECK(wmsstv_sstv_session_decode_wav_w(sess, wav_path) == 1, "session decode wav");
	wmsstv_sstv_session_get_snapshot(sess, &sn);
	BENCH_CHECK(sn.active_mode == WMSSTV_MODE_ROBOT_36 && sn.rx_lines == 240, "session decoded Robot 36 240 lines");
	wmsstv_sstv_session_destroy(sess);
	wmsstv_dsp_shutdown();
	DeleteFileW(wav_path);

	printf("[PASS] power_lock + sstv_image (large_alloc total_virtual=%u, active=%u) + sstv_session\n",
		(unsigned)s1.total_virtual_allocs, (unsigned)s1.active_count);
	return 0;
}

static int test_m4_dsp_plugins(void)
{
	wmsstv_dsp_bench_result_t b_gen, b_fp;
	const wmsstv_dsp_vtable_t *vt;

	printf("\n=== Milestone 4: DSP Plugin ABI, Fallback & Dual-Backend Regression ===\n");
	wmsstv_dsp_init();
	wmsstv_dsp_unload_plugin();

	/* 1. Missing DLL fallback & reason check */
	BENCH_CHECK(wmsstv_dsp_try_load_plugin(L"nonexistent_plugin_1234.dll") == 0, "missing plugin rejected");
	BENCH_CHECK(strcmp(wmsstv_dsp_get_last_reason(), "DLL_NOT_FOUND") == 0, "missing reason == DLL_NOT_FOUND");
	BENCH_CHECK(strcmp(wmsstv_dsp_get_vtable()->backend_name, "generic_fixed_q15") == 0, "fallback built-in");

	/* 2. Micro-benchmark built-in Q15 baseline */
	BENCH_CHECK(wmsstv_dsp_run_microbench(wmsstv_dsp_get_generic_vtable(), 44U, &b_gen) == 1, "bench generic");

	/* 3. Load sibling wmsstv_dsp_x86_fp.dll and verify full 10+20 SSTV suite */
	BENCH_CHECK(wmsstv_dsp_loader_apply(WMSSTV_DSP_PREF_X86_FP, 0) == 1, "load wmsstv_dsp_x86_fp.dll");
	vt = wmsstv_dsp_get_vtable();
	BENCH_CHECK(strcmp(vt->backend_name, "x86_fp_plugin") == 0, "active backend is x86_fp_plugin");
	BENCH_CHECK(wmsstv_dsp_run_microbench(vt, 44U, &b_fp) == 1, "bench x86_fp_plugin");

	printf("[PASS] Plugin microbench (%.1fs): Q15 demod=%lu ms fft=%lu ms | x86_fp demod=%lu ms fft=%lu ms\n",
		b_gen.audio_sec, (unsigned long)b_gen.demod_ms, (unsigned long)b_gen.fft_ms,
		(unsigned long)b_fp.demod_ms, (unsigned long)b_fp.fft_ms);

	printf("\n--- Running Full 10-Mode + 20 Harsh-Channel Suite on [x86_fp_plugin] ---\n");
	if (bench_run_sstv_tests() != 0) {
		fprintf(stderr, "[FAIL] x86_fp_plugin failed SSTV regression suite\n");
		wmsstv_dsp_unload_plugin();
		return 1;
	}

	/* 4. Unload plugin and verify clean reversion to built-in */
	BENCH_CHECK(wmsstv_dsp_loader_apply(WMSSTV_DSP_PREF_BUILTIN, 0) == 1, "revert to builtin");
	BENCH_CHECK(strcmp(wmsstv_dsp_get_vtable()->backend_name, "generic_fixed_q15") == 0, "reverted backend");
	printf("[PASS] DSP plugin lifecycle, ABI check & dual-backend regression\n");
	return 0;
}

static int test_m5_ini_config(void)
{
	wmsstv_app_config_t a, b;
	wchar_t tmp_dir[MAX_PATH], ini_path[MAX_PATH];

	GetTempPathW(MAX_PATH - 40, tmp_dir);
	_snwprintf(ini_path, MAX_PATH - 1, L"%swmsstv_test_cfg.ini", tmp_dir);
	ini_path[MAX_PATH - 1] = L'\0';
	DeleteFileW(ini_path);

	/* 1. Missing file falls back to defaults */
	BENCH_CHECK(wmsstv_config_load_w(&a, ini_path) == 0, "missing ini returns 0");
	BENCH_CHECK(a.default_workspace_sstv == 1 && a.sample_rate == 11025 && a.overlay_enabled == 1, "defaults valid");

	/* 2. Save custom config & reload roundtrip */
	a.default_workspace_sstv = 0;
	a.keep_backlight = 0;
	a.auto_save_rx = 0;
	strncpy(a.language, "zh-CN", WMSSTV_INI_LANG_MAX - 1);
	a.default_mode = 8; /* PD120 */
	a.sample_rate = 16000;
	a.manual_slant_ppm = -1250;
	a.manual_freq_offset_hz = 15;
	strncpy(a.callsign, "BG7INI", WMSSTV_INI_TEXT_MAX - 1);
	strncpy(a.subtitle, "GRID OL63", WMSSTV_INI_TEXT_MAX - 1);
	a.overlay_enabled = 0;
	a.preferred_backend = 2; /* ARMV5TE */
	BENCH_CHECK(wmsstv_config_save_w(&a, ini_path) == 1, "save ini");

	BENCH_CHECK(wmsstv_config_load_w(&b, ini_path) == 1, "reload ini");
	BENCH_CHECK(b.default_workspace_sstv == 0 && b.keep_backlight == 0 && b.auto_save_rx == 0, "general roundtrip");
	BENCH_CHECK(strcmp(b.language, "zh-CN") == 0, "language roundtrip");
	BENCH_CHECK(b.default_mode == 8 && b.sample_rate == 16000 && b.manual_slant_ppm == -1250 && b.manual_freq_offset_hz == 15, "sstv roundtrip");
	BENCH_CHECK(strcmp(b.callsign, "BG7INI") == 0 && strcmp(b.subtitle, "GRID OL63") == 0 && b.overlay_enabled == 0, "overlay roundtrip");
	BENCH_CHECK(b.preferred_backend == 2, "dsp backend roundtrip");

	/* 3. Crash-recovery fallback: if primary .ini is truncated to 0 B, recover from .bak */
	{
		wchar_t bak_p[MAX_PATH];
		HANDLE hf;
		wmsstv_app_config_t c;
		_snwprintf(bak_p, MAX_PATH - 1, L"%s.bak", ini_path); bak_p[MAX_PATH - 1] = L'\0';
		DeleteFileW(bak_p);
		BENCH_CHECK(MoveFileW(ini_path, bak_p) != 0, "simulate crash leaving .bak");
		hf = CreateFileW(ini_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf); /* 0-byte corrupt primary */
		BENCH_CHECK(wmsstv_config_load_w(&c, ini_path) == 1, "recover from .bak");
		BENCH_CHECK(strcmp(c.callsign, "BG7INI") == 0 && strcmp(c.language, "zh-CN") == 0, "recovered values match");
		DeleteFileW(bak_p);
	}
	DeleteFileW(ini_path);

	/* 4. Bounded 128 KiB diagnostic logger cap test */
	{
		wchar_t log_p[MAX_PATH];
		int k;
		HANDLE hf;
		DWORD sz = 0;
		_snwprintf(log_p, MAX_PATH - 1, L"%swmsstv_test_diag.log", tmp_dir); log_p[MAX_PATH - 1] = L'\0';
		wmsstv_diag_begin_w(log_p, 1);
		BENCH_CHECK(wmsstv_diag_is_enabled() == 1, "diag_log enabled");
		for (k = 0; k < 2000; ++k) {
			wmsstv_diag_logf("bench", "line=%d payload=0123456789abcdefghijklmnopqrstuvwxyz0123456789", k);
		}
		wmsstv_diag_end();
		hf = CreateFileW(log_p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		BENCH_CHECK(hf != INVALID_HANDLE_VALUE, "diag_log created");
		sz = GetFileSize(hf, NULL);
		CloseHandle(hf);
		BENCH_CHECK(sz > 100000U && sz <= WMSSTV_DIAG_MAX_BYTES, "diag_log respects 128 KiB cap");
		DeleteFileW(log_p);
	}

	printf("[PASS] ini_config (atomic swap + .bak recovery) + diag_log (128 KiB cap)\n");
	return 0;
}

static int test_i18n(void)
{
	wchar_t exe_dir[MAX_PATH], lang_dir[MAX_PATH], en_p[MAX_PATH], zh_p[MAX_PATH];
	wchar_t tmp_dir[MAX_PATH], ext_dir[MAX_PATH], ja_p[MAX_PATH];
	wchar_t *slash;
	int matched = 0, missing = 0, idx, i;
	FILE *fp;

	/* Resolve repo resources\lang relative to build\out\Win32\<Cfg>\sstv_bench.exe */
	BENCH_CHECK(GetModuleFileNameW(NULL, exe_dir, MAX_PATH - 1) > 0, "exe path");
	for (i = 0; i < 5; ++i) {
		slash = wcsrchr(exe_dir, L'\\');
		BENCH_CHECK(slash != NULL, "strip path");
		*slash = L'\0';
	}
	_snwprintf(lang_dir, MAX_PATH - 1, L"%s\\resources\\lang", exe_dir); lang_dir[MAX_PATH - 1] = L'\0';
	_snwprintf(en_p, MAX_PATH - 1, L"%s\\en-US.lang", lang_dir); en_p[MAX_PATH - 1] = L'\0';
	_snwprintf(zh_p, MAX_PATH - 1, L"%s\\zh-CN.lang", lang_dir); zh_p[MAX_PATH - 1] = L'\0';

	/* 1. Validate 100% key completeness in both en-US.lang and zh-CN.lang */
	BENCH_CHECK(wmsstv_i18n_validate_file_w(en_p, &matched, &missing) == 1, "parse en-US.lang");
	BENCH_CHECK(matched == (int)STR_WMSSTV_COUNT && missing == 0, "en-US.lang 100% key coverage");
	BENCH_CHECK(wmsstv_i18n_validate_file_w(zh_p, &matched, &missing) == 1, "parse zh-CN.lang");
	BENCH_CHECK(matched == (int)STR_WMSSTV_COUNT && missing == 0, "zh-CN.lang 100% key coverage");

	/* 2. Init + scan repo catalogs + test LANGID matching */
	wmsstv_i18n_init(NULL, "en-US");
	BENCH_CHECK(wmsstv_i18n_scan_dir_w(lang_dir) >= 2, "scan resources/lang");
	idx = wmsstv_i18n_match_langid(0x0804);
	BENCH_CHECK(idx >= 0 && strcmp(wmsstv_i18n_get_info(idx)->code, "zh-CN") == 0, "0x0804 -> zh-CN");
	idx = wmsstv_i18n_match_langid(0x1004);
	BENCH_CHECK(idx >= 0 && strcmp(wmsstv_i18n_get_info(idx)->code, "zh-CN") == 0, "0x1004 -> zh-CN");
	idx = wmsstv_i18n_match_langid(0x0409);
	BENCH_CHECK(idx >= 0 && strcmp(wmsstv_i18n_get_info(idx)->code, "en-US") == 0, "0x0409 -> en-US");
	idx = wmsstv_i18n_match_langid(0x0404);
	BENCH_CHECK(idx >= 0 && strcmp(wmsstv_i18n_get_info(idx)->code, "en-US") == 0, "0x0404 -> en-US fallback");

	/* 3. Switch live en-US <-> zh-CN */
	BENCH_CHECK(wmsstv_i18n_select("zh-CN", 0) == 1, "select zh-CN");
	BENCH_CHECK(wcscmp(wmsstv_tr(STR_BTN_RX), L"\x63A5\x6536") == 0, "zh-CN btn_rx == 接收");
	BENCH_CHECK(wcsstr(wmsstv_tr(STR_DSP_REJECT_FMT), L"\r\n") != NULL, "newline unescape \\n -> \\r\\n");
	BENCH_CHECK(wmsstv_i18n_select("en-US", 0) == 1, "select en-US");
	BENCH_CHECK(wcscmp(wmsstv_tr(STR_BTN_RX), L"RX") == 0, "en-US btn_rx == RX");

	/* 4. Drop-in 3rd language extensibility + partial fallback test */
	GetTempPathW(MAX_PATH - 40, tmp_dir);
	_snwprintf(ext_dir, MAX_PATH - 1, L"%swmsstv_i18n_ext", tmp_dir); ext_dir[MAX_PATH - 1] = L'\0';
	CreateDirectoryW(ext_dir, NULL);
	_snwprintf(ja_p, MAX_PATH - 1, L"%s\\ja-JP.lang", ext_dir); ja_p[MAX_PATH - 1] = L'\0';
	fp = _wfopen(ja_p, L"wb");
	BENCH_CHECK(fp != NULL, "create temp ja-JP.lang");
	fprintf(fp, "[meta]\ncode=ja-JP\nname=Japanese\nlangids=0x0411\nprimary_langid=0x0011\n[strings]\nbtn_rx=JA_RX\n");
	fclose(fp);
	BENCH_CHECK(wmsstv_i18n_scan_dir_w(ext_dir) == 1, "discover drop-in ja-JP.lang");
	idx = wmsstv_i18n_match_langid(0x0411);
	BENCH_CHECK(idx >= 0 && strcmp(wmsstv_i18n_get_info(idx)->code, "ja-JP") == 0, "0x0411 -> ja-JP");
	BENCH_CHECK(wmsstv_i18n_select("ja-JP", 0) == 1, "select drop-in ja-JP");
	BENCH_CHECK(wcscmp(wmsstv_tr(STR_BTN_RX), L"JA_RX") == 0, "ja-JP translated key");
	BENCH_CHECK(wcscmp(wmsstv_tr(STR_BTN_TX), L"TX") == 0, "ja-JP missing key falls back to en-US");
	DeleteFileW(ja_p);
	RemoveDirectoryW(ext_dir);
	wmsstv_i18n_shutdown();

	printf("[PASS] i18n (keys=%d, en-US/zh-CN 100%% coverage, LANGID match, drop-in 3rd-lang fallback)\n",
		(int)STR_WMSSTV_COUNT);
	return 0;
}

int main(int argc, char **argv)
{
	const char *export_dir = NULL;
	int i;

	for (i = 1; i < argc; ++i) {
		if (strcmp(argv[i], "--export-samples") == 0 && i + 1 < argc) {
			export_dir = argv[++i];
		}
	}

	if (export_dir != NULL) {
		wmsstv_dsp_init();
		if (bench_export_samples(export_dir) != 0) {
			return 10;
		}
		wmsstv_dsp_shutdown();
		return 0;
	}

	printf("=== WMSSTV Milestone 1 + 2 Host Regression Suite (sstv_bench) ===\n");
	if (test_compat_types() != 0) {
		return 1;
	}
	if (test_large_alloc() != 0) {
		return 2;
	}
	if (test_wm_shell_compat() != 0) {
		return 3;
	}
	if (test_dsp_hal() != 0) {
		return 4;
	}
	if (bench_run_audio_tests() != 0) {
		return 5;
	}
	if (bench_run_sstv_tests() != 0) {
		return 6;
	}
	if (test_m3_image_power_session() != 0) {
		return 7;
	}
	if (test_m4_dsp_plugins() != 0) {
		return 8;
	}
	if (test_m5_ini_config() != 0) {
		return 9;
	}
	if (test_i18n() != 0) {
		return 10;
	}
	printf("\n=== ALL MILESTONE 1..5 SELF-TESTS PASSED ===\n");
	return 0;
}
