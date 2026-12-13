/*
 * plugin_loader.h -- Dynamic DSP plugin discovery, INI preference persistence,
 *                    SEH-safe activation, and built-in micro-benchmark helper
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero CWD assumptions.
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_DSP_PLUGIN_LOADER_H
#define WMSSTV_DSP_PLUGIN_LOADER_H

#include "cpu_probe.h"

WMSSTV_EXTERN_C_BEGIN

typedef enum wmsstv_dsp_pref_t {
	WMSSTV_DSP_PREF_AUTO    = 0,
	WMSSTV_DSP_PREF_BUILTIN = 1,
	WMSSTV_DSP_PREF_ARMV5TE = 2,
	WMSSTV_DSP_PREF_VFPV2   = 3,
	WMSSTV_DSP_PREF_ARMV7   = 4,
	WMSSTV_DSP_PREF_X86_FP  = 5,
	WMSSTV_DSP_PREF_ARMV6   = 6
} wmsstv_dsp_pref_t;

typedef struct wmsstv_dsp_bench_result_t {
	const char *backend_name;
	uint32_t    dds_ms;
	uint32_t    demod_ms;
	uint32_t    fft_ms;
	double      audio_sec;
	double      demod_rtf;
} wmsstv_dsp_bench_result_t;

/* Initialize DSP HAL, load `<exe_dir>\wmsstv.ini` preference, and activate best safe backend. */
void              wmsstv_dsp_loader_init(void);
wmsstv_dsp_pref_t wmsstv_dsp_loader_get_pref(void);

/* Apply a preference immediately (and optionally save to `<exe_dir>\wmsstv.ini`).
 * Returns 1 if requested backend is active (or Auto succeeded), 0 if forced backend failed
 * and fell back safely to built-in generic_fixed_q15 (see wmsstv_dsp_get_last_reason()). */
int wmsstv_dsp_loader_apply(wmsstv_dsp_pref_t pref, int save_ini);

/* Build `<exe_dir>\<filename>` into out_path. Returns 1 on success. */
int wmsstv_dsp_build_sibling_path_w(const wchar_t *filename, wchar_t *out_path, size_t max_chars);

/* Run ~2.0 s @ 11025 Hz synthetic micro-benchmark (dds + sstv_fm_demod + fft256_mag) on `vt`. */
int wmsstv_dsp_run_microbench(const wmsstv_dsp_vtable_t *vt, uint32_t audio_blocks_1024,
	wmsstv_dsp_bench_result_t *out_res);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_DSP_PLUGIN_LOADER_H */
