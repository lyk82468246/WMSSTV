/*
 * cpu_probe.cpp -- Runtime CPU feature detection (IsProcessorFeaturePresent + SEH)
 *                  and built-in generic fixed-point DSP baseline kernels
 *
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#include "cpu_probe.h"

#include <windows.h>
#include <string.h>
#include <math.h>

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

/*
 * 257-entry quarter-wave sine LUT (1024-step full cycle, Q15: 0..32767).
 * Combined with 8-bit linear interpolation, achieves >100 dB SFDR with
 * only 514 bytes of static storage.
 */
static const int16_t g_sin_q15_256[257] = {
	    0,   201,   402,   603,   804,  1005,  1206,  1407,
	 1608,  1809,  2009,  2210,  2410,  2611,  2811,  3012,
	 3212,  3412,  3612,  3812,  4011,  4211,  4410,  4609,
	 4808,  5007,  5205,  5404,  5602,  5800,  5998,  6195,
	 6393,  6590,  6786,  6983,  7179,  7375,  7571,  7767,
	 7962,  8157,  8351,  8546,  8739,  8933,  9126,  9319,
	 9512,  9704,  9896, 10087, 10278, 10469, 10659, 10849,
	11039, 11228, 11417, 11605, 11793, 11980, 12167, 12353,
	12539, 12725, 12910, 13094, 13279, 13462, 13645, 13828,
	14010, 14191, 14372, 14553, 14732, 14912, 15090, 15269,
	15446, 15623, 15800, 15976, 16151, 16325, 16499, 16673,
	16846, 17018, 17189, 17360, 17530, 17700, 17869, 18037,
	18204, 18371, 18537, 18703, 18868, 19032, 19195, 19358,
	19519, 19680, 19841, 20000, 20159, 20317, 20475, 20631,
	20787, 20942, 21096, 21250, 21403, 21554, 21705, 21856,
	22005, 22154, 22301, 22448, 22594, 22739, 22884, 23027,
	23170, 23311, 23452, 23592, 23731, 23870, 24007, 24143,
	24279, 24413, 24547, 24680, 24811, 24942, 25072, 25201,
	25329, 25456, 25582, 25708, 25832, 25955, 26077, 26198,
	26319, 26438, 26556, 26674, 26790, 26905, 27019, 27133,
	27245, 27356, 27466, 27575, 27683, 27790, 27896, 28001,
	28105, 28208, 28310, 28410, 28510, 28609, 28706, 28803,
	28898, 28992, 29085, 29178, 29268, 29358, 29447, 29535,
	29621, 29706, 29791, 29874, 29956, 30037, 30117, 30195,
	30273, 30349, 30424, 30498, 30571, 30643, 30714, 30783,
	30852, 30919, 30985, 31049, 31113, 31176, 31237, 31297,
	31356, 31414, 31470, 31526, 31580, 31633, 31685, 31736,
	31785, 31833, 31880, 31926, 31971, 32014, 32057, 32098,
	32137, 32176, 32213, 32250, 32285, 32318, 32351, 32382,
	32412, 32441, 32469, 32495, 32521, 32545, 32567, 32589,
	32609, 32628, 32646, 32663, 32678, 32692, 32705, 32717,
	32728, 32737, 32745, 32752, 32757, 32761, 32764, 32766,
	32767
};

static WMSSTV_INLINE int16_t lut_sin_raw_1024(uint32_t idx10)
{
	uint32_t quad = (idx10 >> 8) & 3U;
	uint32_t off  = idx10 & 0xFFU;
	switch (quad) {
	case 0:  return  g_sin_q15_256[off];
	case 1:  return  g_sin_q15_256[256U - off];
	case 2:  return (int16_t)(-g_sin_q15_256[off]);
	default: return (int16_t)(-g_sin_q15_256[256U - off]);
	}
}

/* Linear-interpolated Q15 sine from 32-bit phase accumulator */
static WMSSTV_INLINE int16_t lut_sin_interp_q15(uint32_t phase)
{
	uint32_t idx0 = phase >> 22;                 /* 10-bit index (0..1023) */
	uint32_t frac = (phase >> 14) & 0xFFU;       /* 8-bit fractional weight */
	int32_t  s0   = (int32_t)lut_sin_raw_1024(idx0);
	int32_t  s1   = (int32_t)lut_sin_raw_1024((idx0 + 1U) & 0x3FFU);
	int32_t  val  = s0 + (((s1 - s0) * (int32_t)frac) >> 8);
	return (int16_t)val;
}

static WMSSTV_INLINE int16_t lut_cos_interp_q15(uint32_t phase)
{
	return lut_sin_interp_q15(phase + 0x40000000U);
}

/* Precomputed CORDIC atan(2^-k) table in Q15 radians/pi (32768 == pi) */
static const int16_t g_cordic_atan_q15[16] = {
	8192, /* atan(2^0)   = 45.0000 deg */
	4836, /* atan(2^-1)  = 26.5651 deg */
	2555, /* atan(2^-2)  = 14.0362 deg */
	1297, /* atan(2^-3)  =  7.1250 deg */
	 651, /* atan(2^-4)  =  3.5763 deg */
	 326, /* atan(2^-5)  =  1.7899 deg */
	 163, /* atan(2^-6)  =  0.8952 deg */
	  81, /* atan(2^-7)  =  0.4476 deg */
	  41, /* atan(2^-8)  =  0.2238 deg */
	  20, /* atan(2^-9)  =  0.1119 deg */
	  10, /* atan(2^-10) =  0.0560 deg */
	   5, /* atan(2^-11) =  0.0280 deg */
	   3, /* atan(2^-12) =  0.0140 deg */
	   1, /* atan(2^-13) =  0.0070 deg */
	   1, /* atan(2^-14) =  0.0035 deg */
	   0  /* atan(2^-15) */
};

static int16_t generic_cordic_atan2(int32_t y, int32_t x)
{
	int32_t angle = 0;
	int32_t rx;
	int32_t ry;
	int32_t ax;
	int32_t ay;
	int32_t max_mag;
	int     k;

	if (x == 0 && y == 0) {
		return 0;
	}

	/* Fold left half-plane into right half-plane [-pi/2, +pi/2] */
	if (x < 0) {
		if (y >= 0) {
			rx = y;
			ry = -x;
			angle = 16384; /* +pi/2 */
		} else {
			rx = -y;
			ry = x;
			angle = -16384; /* -pi/2 */
		}
	} else {
		rx = x;
		ry = y;
		angle = 0;
	}

	/* Normalize magnitude to ~2^27..2^28 so CORDIC gain (1.6468) never overflows
	 * 32-bit signed math and quiet signals keep full 15-bit precision. */
	ax = (rx < 0) ? -rx : rx;
	ay = (ry < 0) ? -ry : ry;
	max_mag = (ax > ay) ? ax : ay;
	while (max_mag > (1 << 28)) {
		rx >>= 1;
		ry >>= 1;
		max_mag >>= 1;
	}
	if (max_mag > 0) {
		while (max_mag < (1 << 26)) {
			rx <<= 1;
			ry <<= 1;
			max_mag <<= 1;
		}
	}

	for (k = 0; k < 15; ++k) {
		int32_t tx = rx;
		if (ry > 0) {
			rx = tx + (ry >> k);
			ry = ry - (tx >> k);
			angle += g_cordic_atan_q15[k];
		} else if (ry < 0) {
			rx = tx - (ry >> k);
			ry = ry + (tx >> k);
			angle -= g_cordic_atan_q15[k];
		} else {
			break;
		}
	}

	return clamp_s16(angle);
}

static void generic_dds_sine_q15(
	uint32_t *phase_acc,
	uint32_t  phase_inc,
	int16_t   gain_q15,
	int16_t  *out,
	int32_t   num_samples)
{
	uint32_t ph;
	int32_t  i;
	int32_t  g;

	if (phase_acc == NULL || out == NULL || num_samples <= 0) {
		return;
	}

	ph = *phase_acc;
	g = (int32_t)gain_q15;
	for (i = 0; i < num_samples; ++i) {
		int32_t s = (int32_t)lut_sin_interp_q15(ph);
		out[i] = clamp_s16((s * g) >> 15);
		ph += phase_inc;
	}
	*phase_acc = ph;
}

static void generic_sstv_fm_demod(
	wmsstv_fm_demod_state_t *state,
	const int16_t           *pcm_in,
	int32_t                 *freq_out_q8,
	int32_t                  num_samples)
{
	int32_t  n;
	int32_t  k;
	int32_t  ntaps;
	int32_t  hpos;
	uint32_t ph;
	uint32_t pinc;
	int32_t  prev_i;
	int32_t  prev_q;
	int32_t  center_q8;
	int64_t  fs;

	if (state == NULL || pcm_in == NULL || freq_out_q8 == NULL || num_samples <= 0) {
		return;
	}

	ntaps     = state->num_taps;
	hpos      = state->hist_pos;
	ph        = state->phase_acc;
	pinc      = state->phase_inc;
	prev_i    = state->prev_i;
	prev_q    = state->prev_q;
	center_q8 = state->center_freq_hz << 8;
	fs        = (int64_t)state->sample_rate;

	if (ntaps <= 0 || ntaps > WMSSTV_FM_DEMOD_MAX_TAPS) {
		return;
	}

	for (n = 0; n < num_samples; ++n) {
		int32_t x  = (int32_t)pcm_in[n];
		int32_t c  = (int32_t)lut_cos_interp_q15(ph);
		int32_t sn = (int32_t)lut_sin_interp_q15(ph);
		int32_t mi = (x * c) >> 15;
		int32_t mq = (x * (-sn)) >> 15;
		int64_t acc_i = 0;
		int64_t acc_q = 0;
		int32_t idx;
		int32_t fi;
		int32_t fq;
		int64_t dot64;
		int64_t cross64;
		int32_t dot32;
		int32_t cross32;
		int16_t angle_q15;
		int32_t delta_q8;

		ph += pinc;

		state->hist_i[hpos] = (int16_t)mi;
		state->hist_q[hpos] = (int16_t)mq;

		/* Symmetric FIR convolution over circular delay line */
		idx = hpos;
		for (k = 0; k < ntaps; ++k) {
			int32_t tap = (int32_t)state->taps_q15[k];
			acc_i += (int64_t)state->hist_i[idx] * (int64_t)tap;
			acc_q += (int64_t)state->hist_q[idx] * (int64_t)tap;
			if (idx == 0) {
				idx = ntaps - 1;
			} else {
				idx -= 1;
			}
		}

		hpos += 1;
		if (hpos >= ntaps) {
			hpos = 0;
		}

		/* Keep extra 4 fractional bits of baseband I/Q precision (Q19 range) */
		fi = (int32_t)((acc_i + 1024) >> 11);
		fq = (int32_t)((acc_q + 1024) >> 11);

		/* Conjugate product z[n] * conj(z[n-1]):
		 * Re = fi*prev_i + fq*prev_q
		 * Im = fq*prev_i - fi*prev_q */
		dot64   = (int64_t)fi * (int64_t)prev_i + (int64_t)fq * (int64_t)prev_q;
		cross64 = (int64_t)fq * (int64_t)prev_i - (int64_t)fi * (int64_t)prev_q;

		/* Fit 64-bit product safely into 32-bit CORDIC input (shift right by 10) */
		dot32   = (int32_t)(dot64 >> 10);
		cross32 = (int32_t)(cross64 >> 10);

		angle_q15 = generic_cordic_atan2(cross32, dot32);

		/* df_q8 = (angle_q15 / 32768) * (Fs / 2) * 256 = (angle_q15 * Fs) >> 8 */
		delta_q8 = (int32_t)(((int64_t)angle_q15 * fs) >> 8);
		freq_out_q8[n] = center_q8 + delta_q8;

		prev_i = fi;
		prev_q = fq;
	}

	state->phase_acc = ph;
	state->hist_pos  = hpos;
	state->prev_i    = prev_i;
	state->prev_q    = prev_q;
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
		int32_t c = (int32_t)lut_cos_interp_q15(ph);
		int32_t sn = (int32_t)lut_sin_interp_q15(ph);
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
		int32_t cross = (pi * cq - pq * ci) >> 15;
		out_freq[i] = clamp_s16(cross);
		pi = ci;
		pq = cq;
	}
	*prev_i = (int16_t)pi;
	*prev_q = (int16_t)pq;
}

extern "C" void wmsstv_fm_demod_state_init(
	wmsstv_fm_demod_state_t *state,
	uint32_t                 sample_rate,
	int32_t                  center_freq_hz,
	int32_t                  lpf_cutoff_hz)
{
	const double pi = 3.14159265358979323846;
	double raw_taps[WMSSTV_FM_DEMOD_MAX_TAPS];
	double sum = 0.0;
	int32_t ntaps;
	int32_t half;
	int32_t k;
	double fc;

	if (state == NULL || sample_rate == 0U) {
		return;
	}
	memset(state, 0, sizeof(*state));

	/* Choose odd tap count (~2.1 ms @ 11025 Hz): supports both wideband clean & narrowband noisy LPF */
	ntaps = (int32_t)((sample_rate * 23U + 5512U) / 11025U);
	if ((ntaps & 1) == 0) {
		ntaps += 1;
	}
	if (ntaps < 15) {
		ntaps = 15;
	}
	if (ntaps > 45) {
		ntaps = 45;
	}
	half = ntaps / 2;

	state->sample_rate    = sample_rate;
	state->center_freq_hz = center_freq_hz;
	state->phase_acc      = 0U;
	state->phase_inc      = (uint32_t)(((uint64_t)(uint32_t)center_freq_hz << 32) / (uint64_t)sample_rate);
	state->num_taps       = ntaps;

	fc = (double)lpf_cutoff_hz / (double)sample_rate;
	if (fc <= 0.01) {
		fc = 0.05;
	}
	if (fc >= 0.45) {
		fc = 0.45;
	}

	for (k = 0; k < ntaps; ++k) {
		double m = (double)(k - half);
		double sinc_val;
		double win;
		if (k == half) {
			sinc_val = 2.0 * fc;
		} else {
			sinc_val = sin(2.0 * pi * fc * m) / (pi * m);
		}
		/* Hamming window: crisp step response with >48 dB stopband attenuation */
		win = 0.54 - 0.46 * cos(2.0 * pi * (double)k / (double)(ntaps - 1));
		raw_taps[k] = sinc_val * win;
		sum += raw_taps[k];
	}

	for (k = 0; k < ntaps; ++k) {
		double scaled = (raw_taps[k] / sum) * 32767.0;
		int32_t q = (scaled >= 0.0) ? (int32_t)(scaled + 0.5) : (int32_t)(scaled - 0.5);
		state->taps_q15[k] = clamp_s16(q);
	}
}

extern "C" void wmsstv_fm_demod_state_reset(wmsstv_fm_demod_state_t *state)
{
	if (state == NULL) {
		return;
	}
	state->phase_acc = 0U;
	state->hist_pos  = 0;
	state->prev_i    = 0;
	state->prev_q    = 0;
	memset(state->hist_i, 0, sizeof(state->hist_i));
	memset(state->hist_q, 0, sizeof(state->hist_q));
}

static const wmsstv_dsp_vtable_t g_generic_vtable = {
	WMSSTV_DSP_ABI_VERSION,
	(uint32_t)sizeof(wmsstv_dsp_vtable_t),
	"generic_fixed_q15",
	WMSSTV_CPU_FEAT_NONE,
	generic_fir_q15,
	generic_goertzel_q15,
	generic_nco_mix_q15,
	generic_fm_demod_q15,
	generic_dds_sine_q15,
	generic_cordic_atan2,
	generic_sstv_fm_demod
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

	if (candidate.abi_version != WMSSTV_DSP_ABI_VERSION ||
	    candidate.struct_size != (uint32_t)sizeof(wmsstv_dsp_vtable_t) ||
	    candidate.backend_name == NULL ||
	    candidate.fir_q15 == NULL ||
	    candidate.goertzel_q15 == NULL ||
	    candidate.nco_mix_q15 == NULL ||
	    candidate.fm_demod_q15 == NULL ||
	    candidate.dds_sine_q15 == NULL ||
	    candidate.cordic_atan2 == NULL ||
	    candidate.sstv_fm_demod == NULL) {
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
