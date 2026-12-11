/*
 * cpu_probe.cpp -- Runtime CPU feature detection (IsProcessorFeaturePresent + SEH)
 *                  and built-in generic fixed-point DSP baseline kernels
 *
 * Part of WMSSTV (GPLv2).
 */

#include "cpu_probe.h"

#include <windows.h>
#include <string.h>

/* WinCE processor feature IDs (define if omitted by desktop or older headers) */
#ifndef PF_ARM_V4
#define PF_ARM_V4  18
#endif
#ifndef PF_ARM_V5
#define PF_ARM_V5  19
#endif
#ifndef PF_ARM_V6
#define PF_ARM_V6  20
#endif
#ifndef PF_ARM_V7
#define PF_ARM_V7  21
#endif
#ifndef PF_ARM_VFP_SINGLE_PRECISION
#define PF_ARM_VFP_SINGLE_PRECISION 24
#endif
#ifndef PF_ARM_VFP_DOUBLE_PRECISION
#define PF_ARM_VFP_DOUBLE_PRECISION 25
#endif
#ifndef PF_ARM_INTEL_WMMX
#define PF_ARM_INTEL_WMMX 29
#endif
#ifndef PF_XMMI64_INSTRUCTIONS_AVAILABLE
#define PF_XMMI64_INSTRUCTIONS_AVAILABLE 10
#endif

/* =========================================================================
 * Built-in Generic Fixed-Point Baseline DSP Kernels (ARMV4I / x86 safe)
 * ========================================================================= */

static WMSSTV_INLINE int16_t clamp_s16(int32_t v)
{
	if (v > 32767) {
		return 32767;
	}
	if (v < -32768) {
		return -32768;
	}
	return (int16_t)v;
}

/* 64-entry quarter-wave sine LUT (Q15: 0..32767) for generic NCO mixer */
static const int16_t g_sin_q15_64[65] = {
	    0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
	 6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
	12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
	18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
	23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
	27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
	30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
	32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
	32767
};

static int16_t lut_sin_q15(uint32_t phase)
{
	/* Top 8 bits index 256 steps around 2*pi */
	uint32_t idx = (phase >> 24) & 0xFFU;
	uint32_t quad = idx >> 6;
	uint32_t off = idx & 0x3FU;
	switch (quad) {
	case 0:  return  g_sin_q15_64[off];
	case 1:  return  g_sin_q15_64[64 - off];
	case 2:  return (int16_t)(-g_sin_q15_64[off]);
	default: return (int16_t)(-g_sin_q15_64[64 - off]);
	}
}

static int16_t lut_cos_q15(uint32_t phase)
{
	return lut_sin_q15(phase + 0x40000000U);
}

static void generic_fir_q15(
	const int16_t *in,
	const int16_t *taps,
	int32_t        num_taps,
	int16_t       *out,
	int32_t        num_samples)
{
	int32_t n;
	int32_t k;
	if (in == NULL || taps == NULL || out == NULL || num_taps <= 0 || num_samples <= 0) {
		return;
	}
	for (n = 0; n < num_samples; ++n) {
		int64_t acc = 0;
		for (k = 0; k < num_taps; ++k) {
			acc += (int64_t)in[n + k] * (int64_t)taps[k];
		}
		out[n] = clamp_s16((int32_t)((acc + 16384) >> 15));
	}
}

static int32_t generic_goertzel_q15(
	const int16_t *in,
	int32_t        num_samples,
	int32_t        coeff_q14)
{
	int32_t s_prev = 0;
	int32_t s_prev2 = 0;
	int32_t i;
	int64_t p1;
	int64_t p2;
	int64_t p3;
	int64_t power;

	if (in == NULL || num_samples <= 0) {
		return 0;
	}

	for (i = 0; i < num_samples; ++i) {
		/* Scale input down slightly to avoid 32-bit overflow on long blocks */
		int32_t x = (int32_t)in[i] >> 4;
		int32_t prod = (int32_t)(((int64_t)coeff_q14 * (int64_t)s_prev) >> 14);
		int32_t s = x + prod - s_prev2;
		s_prev2 = s_prev;
		s_prev = s;
	}

	p1 = (int64_t)s_prev * (int64_t)s_prev;
	p2 = (int64_t)s_prev2 * (int64_t)s_prev2;
	p3 = (((int64_t)coeff_q14 * (int64_t)s_prev) >> 14) * (int64_t)s_prev2;
	power = (p1 + p2 - p3) >> 8;
	if (power < 0) {
		return 0;
	}
	if (power > INT32_MAX) {
		return INT32_MAX;
	}
	return (int32_t)power;
}

static void generic_nco_mix_q15(
	const int16_t *in,
	int32_t        num_samples,
	uint32_t      *phase_acc,
	uint32_t       phase_inc,
	int16_t       *out_i,
	int16_t       *out_q)
{
	int32_t  i;
	uint32_t ph;

	if (in == NULL || phase_acc == NULL || out_i == NULL || out_q == NULL || num_samples <= 0) {
		return;
	}

	ph = *phase_acc;
	for (i = 0; i < num_samples; ++i) {
		int32_t s = (int32_t)in[i];
		int32_t c = (int32_t)lut_cos_q15(ph);
		int32_t sn = (int32_t)lut_sin_q15(ph);
		out_i[i] = clamp_s16((s * c) >> 15);
		out_q[i] = clamp_s16((s * (-sn)) >> 15);
		ph += phase_inc;
	}
	*phase_acc = ph;
}

static void generic_fm_demod_q15(
	const int16_t *in_i,
	const int16_t *in_q,
	int32_t        num_samples,
	int16_t       *prev_i,
	int16_t       *prev_q,
	int16_t       *out_freq)
{
	int32_t i;
	int32_t pi;
	int32_t pq;

	if (in_i == NULL || in_q == NULL || prev_i == NULL || prev_q == NULL || out_freq == NULL || num_samples <= 0) {
		return;
	}

	pi = (int32_t)(*prev_i);
	pq = (int32_t)(*prev_q);
	for (i = 0; i < num_samples; ++i) {
		int32_t ci = (int32_t)in_i[i];
		int32_t cq = (int32_t)in_q[i];
		/* Im(curr * conj(prev)) = pi*cq - pq*ci */
		int32_t cross = (pi * cq - pq * ci) >> 15;
		out_freq[i] = clamp_s16(cross);
		pi = ci;
		pq = cq;
	}
	*prev_i = (int16_t)pi;
	*prev_q = (int16_t)pq;
}

static const wmsstv_dsp_vtable_t g_generic_vtable = {
	WMSSTV_DSP_ABI_VERSION,
	(uint32_t)sizeof(wmsstv_dsp_vtable_t),
	"generic_fixed_q15",
	WMSSTV_CPU_FEAT_NONE,
	generic_fir_q15,
	generic_goertzel_q15,
	generic_nco_mix_q15,
	generic_fm_demod_q15
};

/* =========================================================================
 * Runtime CPU Feature Probe (IsProcessorFeaturePresent + SEH guard)
 * ========================================================================= */

static int                  g_dsp_initialized = 0;
static wmsstv_cpu_info_t    g_cpu_info;
static wmsstv_dsp_vtable_t  g_active_vtable;
static HMODULE              g_plugin_module = NULL;

typedef int (*seh_probe_fn)(void);

static int run_seh_probe(seh_probe_fn fn)
{
	int ok = 0;
	if (fn == NULL) {
		return 0;
	}
#if WMSSTV_COMPILER_MSVC
	__try {
		ok = fn();
	} __except (GetExceptionCode() == EXCEPTION_ILLEGAL_INSTRUCTION
		? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
		ok = 0;
	}
#else
	ok = fn();
#endif
	return ok;
}

static int probe_baseline_noop(void)
{
	volatile int32_t a = 12345;
	volatile int32_t b = 6789;
	return ((a * b) == (12345 * 6789)) ? 1 : 0;
}

static void probe_cpu_features(wmsstv_cpu_info_t *info)
{
	uint32_t os_mask = 0;
	uint32_t seh_mask = 0;

	memset(info, 0, sizeof(*info));

#if WMSSTV_ARCH_ARM
	strcpy(info->arch_name, "ARMV4I");
	os_mask |= WMSSTV_CPU_FEAT_ARMV4I;
	if (run_seh_probe(probe_baseline_noop)) {
		seh_mask |= WMSSTV_CPU_FEAT_ARMV4I;
	}

	if (IsProcessorFeaturePresent(PF_ARM_V5)) {
		os_mask |= WMSSTV_CPU_FEAT_ARMV5TE;
	}
	if (IsProcessorFeaturePresent(PF_ARM_INTEL_WMMX)) {
		os_mask |= WMSSTV_CPU_FEAT_WMMX;
	}
	if (IsProcessorFeaturePresent(PF_ARM_VFP_SINGLE_PRECISION) ||
	    IsProcessorFeaturePresent(PF_ARM_VFP_DOUBLE_PRECISION)) {
		os_mask |= WMSSTV_CPU_FEAT_VFPV2;
	}
	if (IsProcessorFeaturePresent(PF_ARM_V7)) {
		os_mask |= WMSSTV_CPU_FEAT_ARMV7;
	}
	/*
	 * Note: Extended ISA execution probes (ARMv5TE QADD/SMULBB, WMMX,
	 * VFPv2 FMAC/FMSR via armasm helper) will populate seh_mask bits when
	 * optional acceleration plugin DLLs are introduced in Milestone 3+.
	 * Until a bit is verified by SEH probe, keep conservative ARMV4I baseline.
	 */
	info->os_reported_mask = os_mask;
	info->seh_verified_mask = seh_mask;
	info->features = os_mask & seh_mask;
#elif WMSSTV_ARCH_X86
	strcpy(info->arch_name, "x86");
	if (IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE)) {
		os_mask |= WMSSTV_CPU_FEAT_X86_SSE2;
		if (run_seh_probe(probe_baseline_noop)) {
			seh_mask |= WMSSTV_CPU_FEAT_X86_SSE2;
		}
	}
	info->os_reported_mask = os_mask;
	info->seh_verified_mask = seh_mask;
	info->features = os_mask & seh_mask;
#else
	strcpy(info->arch_name, "unknown");
	info->os_reported_mask = 0;
	info->seh_verified_mask = 0;
	info->features = 0;
#endif
}

extern "C" void wmsstv_dsp_init(void)
{
	if (g_dsp_initialized) {
		return;
	}
	probe_cpu_features(&g_cpu_info);
	g_active_vtable = g_generic_vtable;
	g_plugin_module = NULL;
	g_dsp_initialized = 1;
}

extern "C" void wmsstv_dsp_shutdown(void)
{
	if (g_plugin_module != NULL) {
		FreeLibrary(g_plugin_module);
		g_plugin_module = NULL;
	}
	g_active_vtable = g_generic_vtable;
	g_dsp_initialized = 0;
}

extern "C" const wmsstv_cpu_info_t *wmsstv_cpu_get_info(void)
{
	if (!g_dsp_initialized) {
		wmsstv_dsp_init();
	}
	return &g_cpu_info;
}

extern "C" const wmsstv_dsp_vtable_t *wmsstv_dsp_get_vtable(void)
{
	if (!g_dsp_initialized) {
		wmsstv_dsp_init();
	}
	return &g_active_vtable;
}

extern "C" const wmsstv_dsp_vtable_t *wmsstv_dsp_get_generic_vtable(void)
{
	return &g_generic_vtable;
}

extern "C" int wmsstv_dsp_try_load_plugin(const wchar_t *dll_path)
{
	HMODULE                    hMod = NULL;
	wmsstv_dsp_plugin_query_fn query_fn = NULL;
	wmsstv_dsp_vtable_t        candidate;

	if (!g_dsp_initialized) {
		wmsstv_dsp_init();
	}
	if (dll_path == NULL || dll_path[0] == 0) {
		return 0;
	}

	hMod = LoadLibraryW(dll_path);
	if (hMod == NULL) {
		return 0;
	}

#if WMSSTV_PLATFORM_WINCE
	query_fn = (wmsstv_dsp_plugin_query_fn)GetProcAddress(hMod, L"wmsstv_dsp_plugin_query");
#else
	query_fn = (wmsstv_dsp_plugin_query_fn)GetProcAddress(hMod, WMSSTV_DSP_PLUGIN_EXPORT_NAME);
#endif
	if (query_fn == NULL) {
		FreeLibrary(hMod);
		return 0;
	}

	memset(&candidate, 0, sizeof(candidate));
	if (!query_fn(&candidate)) {
		FreeLibrary(hMod);
		return 0;
	}

	/* Validate ABI compatibility and verified CPU features */
	if (candidate.abi_version != WMSSTV_DSP_ABI_VERSION ||
	    candidate.struct_size != (uint32_t)sizeof(wmsstv_dsp_vtable_t) ||
	    candidate.backend_name == NULL ||
	    candidate.fir_q15 == NULL ||
	    candidate.goertzel_q15 == NULL ||
	    candidate.nco_mix_q15 == NULL ||
	    candidate.fm_demod_q15 == NULL) {
		FreeLibrary(hMod);
		return 0;
	}

	if ((candidate.required_features & g_cpu_info.features) != candidate.required_features) {
		FreeLibrary(hMod);
		return 0;
	}

	if (g_plugin_module != NULL) {
		FreeLibrary(g_plugin_module);
	}
	g_plugin_module = hMod;
	g_active_vtable = candidate;
	return 1;
}
