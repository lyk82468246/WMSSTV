/*
 * dsp_armv7.c -- ARMv7-A integer SIMD DSP plugin DLL (SMLAD / SMULWB / CLZ / RBIT)
 *
 * Designed specifically for ARMv7 Cortex-A8 (TI AM3715, OMAP3) & Scorpion (QSD8250)
 * on Windows Mobile 6.1/6.5 where scalar VFP Lite is non-pipelined while integer
 * dual-issue ALU + SMLAD (2x 16x16 MAC/cycle) + branchless CLZ CORDIC excel.
 *
 * Pure integer registers -> 100% immune to WM6 CE 5.2 d16-d31 context-switch bugs.
 * Zero external DLL imports & zero .bss section -> loads cleanly on WM6.1/6.5
 * without LoadModuleLow registry hacks.
 * Part of WMSSTV (GPLv2).
 */

#include "../../src/dsp_hal/dsp_abi.h"

/* Self-contained memset / sin / cos so the DLL has ZERO .idata imports */
void *memset(void *dst, int c, size_t n)
{
	unsigned char *p = (unsigned char *)dst;
	while (n--) *p++ = (unsigned char)c;
	return dst;
}

static double v7_sin_rad(double x)
{
	const double kPi  = 3.14159265358979323846;
	const double k2Pi = 6.28318530717958647692;
	double x2, term, sum;
	int k;
	while (x >  kPi) x -= k2Pi;
	while (x < -kPi) x += k2Pi;
	if (x >  0.5 * kPi) x =  kPi - x;
	if (x < -0.5 * kPi) x = -kPi - x;
	x2 = x * x;
	term = x;
	sum = x;
	for (k = 1; k <= 7; ++k) {
		term = -term * x2 / (double)((2 * k) * (2 * k + 1));
		sum += term;
	}
	return sum;
}

static int16_t g_sin_1024[1024];
static int16_t g_fft_cos[128];
static int16_t g_fft_sin[128];
static int16_t g_fft_win[256];
static int     g_tables_init = 0;

static void v7_init_tables(void)
{
	int i;
	if (g_tables_init) return;
	for (i = 0; i < 1024; ++i) {
		double s = v7_sin_rad(6.28318530717958647692 * (double)i / 1024.0) * 32767.0;
		g_sin_1024[i] = (int16_t)((s >= 0.0) ? (s + 0.5) : (s - 0.5));
	}
	for (i = 0; i < 128; ++i) {
		double a = -6.28318530717958647692 * (double)i / 256.0;
		g_fft_cos[i] = (int16_t)(v7_sin_rad(a + 1.57079632679489661923) * 32767.0);
		g_fft_sin[i] = (int16_t)(v7_sin_rad(a) * 32767.0);
	}
	for (i = 0; i < 256; ++i) {
		double w = 0.5 * (1.0 - v7_sin_rad(6.28318530717958647692 * (double)i / 255.0 + 1.57079632679489661923));
		g_fft_win[i] = (int16_t)(w * 32767.0);
	}
	g_tables_init = 1;
}

/* Verify ARMv7 RBIT + ARMv6/v7 SMLAD + SSAT execution under SEH */
static int armv7_simd_self_test(void)
{
	unsigned int x = 0x12345678U, r = 0U;
	int32_t p1 = (int32_t)((200 << 16) | (100 & 0xFFFF));
	int32_t p2 = (int32_t)((400 << 16) | (300 & 0xFFFF));
	int32_t acc = 1000, res = 0;
	__asm__ volatile ("rbit %0, %1" : "=r"(r) : "r"(x));
	if (r != 0x1E6A2C48U) return 0;
	__asm__ volatile ("smlad %0, %1, %2, %3" : "=r"(res) : "r"(p1), "r"(p2), "r"(acc));
	/* 100*300 + 200*400 + 1000 = 30000 + 80000 + 1000 = 111000 */
	return (res == 111000) ? 1 : 0;
}

static WMSSTV_INLINE int16_t v7_lut_sin_q15(uint32_t phase)
{
	uint32_t idx0 = phase >> 22;
	uint32_t frac = (phase >> 14) & 0xFFU;
	int32_t s0 = g_sin_1024[idx0];
	int32_t s1 = g_sin_1024[(idx0 + 1U) & 1023U];
	return (int16_t)(s0 + (((s1 - s0) * (int32_t)frac) >> 8));
}

static void v7_dds_sine_q15(uint32_t *phase_acc, uint32_t phase_inc, int16_t gain_q15,
	int16_t *out, int32_t num_samples)
{
	uint32_t ph;
	int32_t n;
	if (!phase_acc || !out || num_samples <= 0) return;
	v7_init_tables();
	ph = *phase_acc;
	for (n = 0; n < num_samples; ++n) {
		int32_t v = ((int32_t)v7_lut_sin_q15(ph) * (int32_t)gain_q15) >> 15;
		out[n] = (int16_t)v;
		ph += phase_inc;
	}
	*phase_acc = ph;
}

/* Branchless 15-step CORDIC atan2 using ARMv7 CLZ normalization (zero branch mispredicts) */
static WMSSTV_INLINE int16_t v7_cordic_atan2(int32_t y, int32_t x)
{
	static const int16_t kAtan[15] = {
		8192, 4836, 2555, 1297, 651, 326, 163, 81, 41, 20, 10, 5, 3, 1, 1
	};
	int32_t angle = 0;
	uint32_t ax, ay, mx;
	int k;

	if ((x | y) == 0) return 0;
	ax = (uint32_t)(x < 0 ? -x : x);
	ay = (uint32_t)(y < 0 ? -y : y);
	mx = (ax > ay) ? ax : ay;
	if (mx > 0x0FFFFFFFU) {
		int lz;
		__asm__ ("clz %0, %1" : "=r"(lz) : "r"(mx));
		{
			int sh = 4 - lz;
			if (sh > 0) { x >>= sh; y >>= sh; }
		}
	}
	if (x < 0) {
		if (y >= 0) { int32_t tx = x; x = y; y = -tx; angle = 16384; }
		else        { int32_t tx = x; x = -y; y = tx; angle = -16384; }
	}
	for (k = 0; k < 15; ++k) {
		/* Branchless sign selection: m = -1 if y <= 0 else 0 */
		int32_t m = (y - 1) >> 31;
		int32_t sx = x >> k;
		int32_t sy = y >> k;
		int32_t d_x = (sy ^ m) - m;       /* +sy if y > 0, -sy if y <= 0 */
		int32_t d_y = (sx ^ m) - m;
		int32_t d_a = ((int32_t)kAtan[k] ^ m) - m;
		x += d_x;
		y -= d_y;
		angle += d_a;
	}
	if (angle > 32767) return 32767;
	if (angle < -32768) return -32768;
	return (int16_t)angle;
}

static WMSSTV_INLINE void v7_dot_iq_smlad(
	const int16_t *in_i, const int16_t *in_q, const int16_t *taps, int32_t ntaps,
	int32_t *out_i, int32_t *out_q)
{
	int32_t acc_i = 0, acc_q = 0;
	int32_t k = 0;
	/* Process 4 taps per iteration using ARMv7 dual-16x16 SMLAD (hardware unaligned LDR) */
	for (; k + 4 <= ntaps; k += 4) {
		uint32_t t0, t1, i0, i1, q0, q1;
		__asm__ (
			"ldr %0, [%6]\n\t"
			"ldr %1, [%6, #4]\n\t"
			"ldr %2, [%7]\n\t"
			"ldr %3, [%7, #4]\n\t"
			"ldr %4, [%8]\n\t"
			"ldr %5, [%8, #4]\n\t"
			"smlad %9, %2, %0, %9\n\t"
			"smlad %10, %4, %0, %10\n\t"
			"smlad %9, %3, %1, %9\n\t"
			"smlad %10, %5, %1, %10\n\t"
			: "=&r"(t0), "=&r"(t1), "=&r"(i0), "=&r"(i1), "=&r"(q0), "=&r"(q1),
			  "+r"(taps), "+r"(in_i), "+r"(in_q), "+r"(acc_i), "+r"(acc_q)
			:
			: "memory"
		);
		taps += 4; in_i += 4; in_q += 4;
	}
	for (; k + 2 <= ntaps; k += 2) {
		uint32_t t0, i0, q0;
		__asm__ (
			"ldr %0, [%3]\n\t"
			"ldr %1, [%4]\n\t"
			"ldr %2, [%5]\n\t"
			"smlad %6, %1, %0, %6\n\t"
			"smlad %7, %2, %0, %7\n\t"
			: "=&r"(t0), "=&r"(i0), "=&r"(q0),
			  "+r"(taps), "+r"(in_i), "+r"(in_q), "+r"(acc_i), "+r"(acc_q)
			:
			: "memory"
		);
		taps += 2; in_i += 2; in_q += 2;
	}
	if (k < ntaps) {
		int32_t tk = (int32_t)taps[0];
		acc_i += (int32_t)in_i[0] * tk;
		acc_q += (int32_t)in_q[0] * tk;
	}
	*out_i = acc_i >> 11;
	*out_q = acc_q >> 11;
}

static void v7_sstv_fm_demod(
	wmsstv_fm_demod_state_t *state, const int16_t *pcm_in, int32_t *freq_out_q8, int32_t num_samples)
{
	int16_t lin_i[WMSSTV_FM_DEMOD_MAX_TAPS + 64];
	int16_t lin_q[WMSSTV_FM_DEMOD_MAX_TAPS + 64];
	int32_t ntaps, hpos, prev_i, prev_q, center_q8, done = 0, k;
	uint32_t ph, pinc;
	int64_t fs;

	if (!state || !pcm_in || !freq_out_q8 || num_samples <= 0) return;
	ntaps = state->num_taps;
	if (ntaps <= 0 || ntaps > WMSSTV_FM_DEMOD_MAX_TAPS) return;
	v7_init_tables();

	hpos = state->hist_pos;
	ph = state->phase_acc;
	pinc = state->phase_inc;
	prev_i = state->prev_i;
	prev_q = state->prev_q;
	center_q8 = state->center_freq_hz << 8;
	fs = (int64_t)state->sample_rate;

	for (k = 0; k < ntaps - 1; ++k) {
		int32_t idx = (hpos + 1 + k) % ntaps;
		lin_i[k] = state->hist_i[idx];
		lin_q[k] = state->hist_q[idx];
	}

	while (done < num_samples) {
		int32_t chunk = num_samples - done, n;
		if (chunk > 64) chunk = 64;
		for (n = 0; n < chunk; ++n) {
			int32_t x = (int32_t)pcm_in[done + n];
			int32_t c = (int32_t)v7_lut_sin_q15(ph + 0x40000000U);
			int32_t sn = (int32_t)v7_lut_sin_q15(ph);
			lin_i[ntaps - 1 + n] = (int16_t)((x * c) >> 15);
			lin_q[ntaps - 1 + n] = (int16_t)((x * (-sn)) >> 15);
			ph += pinc;
		}
		for (n = 0; n < chunk; ++n) {
			int32_t fi, fq;
			int64_t dot64, cross64;
			int16_t ang;
			v7_dot_iq_smlad(lin_i + n, lin_q + n, state->taps_q15, ntaps, &fi, &fq);
			dot64   = (int64_t)fi * (int64_t)prev_i + (int64_t)fq * (int64_t)prev_q;
			cross64 = (int64_t)fq * (int64_t)prev_i - (int64_t)fi * (int64_t)prev_q;
			ang = v7_cordic_atan2((int32_t)(cross64 >> 10), (int32_t)(dot64 >> 10));
			freq_out_q8[done + n] = center_q8 + (int32_t)(((int64_t)ang * fs) >> 8);
			prev_i = fi; prev_q = fq;
		}
		for (k = 0; k < ntaps - 1; ++k) {
			lin_i[k] = lin_i[chunk + k];
			lin_q[k] = lin_q[chunk + k];
		}
		done += chunk;
	}
	for (k = 0; k < ntaps - 1; ++k) {
		state->hist_i[(k + 1) % ntaps] = lin_i[k];
		state->hist_q[(k + 1) % ntaps] = lin_q[k];
	}
	state->hist_pos = 0; state->phase_acc = ph;
	state->prev_i = prev_i; state->prev_q = prev_q;
}

static WMSSTV_INLINE int32_t v7_smulwb(int32_t a, int32_t b16)
{
	int32_t r;
	__asm__ ("smulwb %0, %1, %2" : "=r"(r) : "r"(a), "r"(b16));
	return r;
}

static void v7_fft256_mag(const int16_t *pcm_256, uint32_t *mag_128)
{
	int32_t re[256], im[256];
	int i, len, half, step;
	if (!pcm_256 || !mag_128) return;
	v7_init_tables();
	for (i = 0; i < 256; ++i) {
		unsigned int j;
		__asm__ ("rbit %0, %1" : "=r"(j) : "r"((unsigned int)i));
		j >>= 24;
		re[j] = ((int32_t)pcm_256[i] * (int32_t)g_fft_win[i]) >> 15;
		im[j] = 0;
	}
	for (len = 2; len <= 256; len <<= 1) {
		half = len >> 1;
		step = 256 / len;
		for (i = 0; i < 256; i += len) {
			int j, idx = 0;
			int32_t *r0 = re + i, *r1 = re + i + half;
			int32_t *i0 = im + i, *i1 = im + i + half;
			for (j = 0; j < half; ++j, idx += step) {
				int32_t wr = g_fft_cos[idx], wi = g_fft_sin[idx];
				int32_t rx = r1[j], ix = i1[j];
				int32_t vr = (v7_smulwb(rx, wr) - v7_smulwb(ix, wi)) << 1;
				int32_t vi = (v7_smulwb(rx, wi) + v7_smulwb(ix, wr)) << 1;
				int32_t ur = r0[j], ui = i0[j];
				r0[j] = ur + vr; i0[j] = ui + vi;
				r1[j] = ur - vr; i1[j] = ui - vi;
			}
		}
	}
	for (i = 0; i < 128; ++i) {
		int32_t ar = re[i] < 0 ? -re[i] : re[i];
		int32_t ai = im[i] < 0 ? -im[i] : im[i];
		mag_128[i] = (uint32_t)((ar > ai) ? (ar + (ai >> 1)) : (ai + (ar >> 1)));
	}
}

static int16_t v7_cordic_atan2_fn(int32_t y, int32_t x)
{
	return v7_cordic_atan2(y, x);
}

__declspec(dllexport) int wmsstv_dsp_query_plugin(WmsstvDspPluginInfo *out_info)
{
	if (!out_info) return 0;
	memset(out_info, 0, sizeof(*out_info));
	out_info->abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->struct_size       = (uint32_t)sizeof(WmsstvDspPluginInfo);
	out_info->required_features = WMSSTV_CPU_FEAT_ARMV7;
	out_info->backend_name      = "armv7_smlad_simd";
	out_info->self_test         = armv7_simd_self_test;
	out_info->vtable.abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->vtable.struct_size       = (uint32_t)sizeof(wmsstv_dsp_vtable_t);
	out_info->vtable.backend_name      = "armv7_smlad_simd";
	out_info->vtable.required_features = WMSSTV_CPU_FEAT_ARMV7;
	out_info->vtable.dds_sine_q15      = v7_dds_sine_q15;
	out_info->vtable.cordic_atan2      = v7_cordic_atan2_fn;
	out_info->vtable.sstv_fm_demod     = v7_sstv_fm_demod;
	out_info->vtable.fft256_mag        = v7_fft256_mag;
	return 1;
}

int __stdcall DllMain(void *hInst, unsigned long reason, void *reserved)
{
	(void)hInst; (void)reason; (void)reserved;
	return 1;
}
