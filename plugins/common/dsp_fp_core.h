/*
 * dsp_fp_core.h -- Shared single-precision floating-point SSTV DSP kernels
 *
 * Used by:
 *   - wmsstv_dsp_vfpv2.dll  (VS2008 ARMV4I + /QRarch5t /QRfpe- /Ot, VFPv2 s0-s31/d0-d15)
 *   - wmsstv_dsp_x86_fp.dll (VS2008 Win32 x86 host verification)
 *   - wmsstv_dsp_armv7.dll  (CeGCC -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp)
 *
 * Strictly C++98 / C89 compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_DSP_FP_CORE_H
#define WMSSTV_DSP_FP_CORE_H

#include "../../src/dsp_hal/dsp_abi.h"
#include <math.h>
#include <string.h>

static float g_fp_sin_1024[1024];
static float g_fp_fft_cos[128];
static float g_fp_fft_sin[128];
static float g_fp_fft_win[256];
static int   g_fp_init = 0;

static void fp_init_tables(void)
{
	int i;
	if (g_fp_init) return;
	for (i = 0; i < 1024; ++i) {
		g_fp_sin_1024[i] = (float)sin(6.28318530717958647692 * (double)i / 1024.0);
	}
	for (i = 0; i < 128; ++i) {
		double a = -6.28318530717958647692 * (double)i / 256.0;
		g_fp_fft_cos[i] = (float)cos(a);
		g_fp_fft_sin[i] = (float)sin(a);
	}
	for (i = 0; i < 256; ++i) {
		g_fp_fft_win[i] = (float)(0.5 * (1.0 - cos(6.28318530717958647692 * (double)i / 255.0)));
	}
	g_fp_init = 1;
}

/* Executes real single-precision FP multiply/add/compare so VFPv2 DLLs trigger
 * EXCEPTION_ILLEGAL_INSTRUCTION cleanly on CPUs without hardware VFP. */
static int fp_self_test(void)
{
	volatile float a = 1.5f;
	volatile float b = 2.25f;
	volatile float c = 0.625f;
	volatile float r = a * b + c; /* exact 4.0f */
	volatile float d = r - 4.0f;
	return (d > -0.0001f && d < 0.0001f) ? 1 : 0;
}

static WMSSTV_INLINE float fp_lut_sin(uint32_t phase)
{
	uint32_t idx0 = phase >> 22;
	float frac = (float)((phase >> 14) & 0xFFU) * (1.0f / 256.0f);
	float s0 = g_fp_sin_1024[idx0];
	float s1 = g_fp_sin_1024[(idx0 + 1U) & 1023U];
	return s0 + (s1 - s0) * frac;
}

/* Fast high-accuracy atan2f (max error < 0.0003 rad across all quadrants). */
static WMSSTV_INLINE float fp_fast_atan2(float y, float x)
{
	const float kPi   = 3.14159265f;
	const float kPi2  = 1.57079633f;
	float ax = (x < 0.0f) ? -x : x;
	float ay = (y < 0.0f) ? -y : y;
	float mn = (ax < ay) ? ax : ay;
	float mx = (ax > ay) ? ax : ay;
	float a, s, r;

	if (mx < 1e-12f) return 0.0f;
	a = mn / mx;
	s = a * a;
	r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
	if (ay > ax) r = kPi2 - r;
	if (x < 0.0f) r = kPi - r;
	if (y < 0.0f) r = -r;
	return r;
}

static void fp_dds_sine_q15(uint32_t *phase_acc, uint32_t phase_inc, int16_t gain_q15,
	int16_t *out, int32_t num_samples)
{
	uint32_t ph;
	float g;
	int32_t n;
	if (!phase_acc || !out || num_samples <= 0) return;
	fp_init_tables();
	ph = *phase_acc;
	g = (float)gain_q15;
	for (n = 0; n < num_samples; ++n) {
		float v = fp_lut_sin(ph) * g;
		int32_t iv = (v >= 0.0f) ? (int32_t)(v + 0.5f) : (int32_t)(v - 0.5f);
		if (iv > 32767) iv = 32767;
		if (iv < -32768) iv = -32768;
		out[n] = (int16_t)iv;
		ph += phase_inc;
	}
	*phase_acc = ph;
}

static void fp_sstv_fm_demod(
	wmsstv_fm_demod_state_t *state,
	const int16_t           *pcm_in,
	int32_t                 *freq_out_q8,
	int32_t                  num_samples)
{
	float lin_i[WMSSTV_FM_DEMOD_MAX_TAPS + 64];
	float lin_q[WMSSTV_FM_DEMOD_MAX_TAPS + 64];
	float taps[WMSSTV_FM_DEMOD_MAX_TAPS];
	int32_t ntaps, half, hpos, done = 0, k;
	uint32_t ph, pinc;
	float prev_i, prev_q, center_q8, freq_scale;

	if (!state || !pcm_in || !freq_out_q8 || num_samples <= 0) return;
	ntaps = state->num_taps;
	if (ntaps <= 0 || ntaps > WMSSTV_FM_DEMOD_MAX_TAPS) return;
	fp_init_tables();

	half = ntaps / 2;
	hpos = state->hist_pos;
	ph = state->phase_acc;
	pinc = state->phase_inc;
	prev_i = (float)state->prev_i;
	prev_q = (float)state->prev_q;
	center_q8 = (float)(state->center_freq_hz << 8);
	/* df_q8 = angle_rad * (Fs / (2*pi)) * 256 */
	freq_scale = ((float)state->sample_rate * 256.0f) * (1.0f / 6.2831853f);

	for (k = 0; k < ntaps; ++k) {
		taps[k] = (float)state->taps_q15[k] * (1.0f / 2048.0f); /* Q15 >> 11 = /2048 */
	}
	for (k = 0; k < ntaps - 1; ++k) {
		int32_t idx = (hpos + 1 + k) % ntaps;
		lin_i[k] = (float)state->hist_i[idx];
		lin_q[k] = (float)state->hist_q[idx];
	}

	while (done < num_samples) {
		int32_t chunk = num_samples - done;
		int32_t n;
		if (chunk > 64) chunk = 64;

		for (n = 0; n < chunk; ++n) {
			float x = (float)pcm_in[done + n];
			float c = fp_lut_sin(ph + 0x40000000U);
			float sn = fp_lut_sin(ph);
			lin_i[ntaps - 1 + n] = x * c;
			lin_q[ntaps - 1 + n] = -x * sn;
			ph += pinc;
		}
		for (n = 0; n < chunk; ++n) {
			const float *pi = lin_i + n;
			const float *pq = lin_q + n;
			float fi = taps[half] * pi[half];
			float fq = taps[half] * pq[half];
			float dot, cross, ang, f_q8;
			for (k = 0; k < half; ++k) {
				float t = taps[k];
				fi += t * (pi[k] + pi[ntaps - 1 - k]);
				fq += t * (pq[k] + pq[ntaps - 1 - k]);
			}
			dot   = fi * prev_i + fq * prev_q;
			cross = fq * prev_i - fi * prev_q;
			ang   = fp_fast_atan2(cross, dot);
			f_q8  = center_q8 + ang * freq_scale;
			freq_out_q8[done + n] = (f_q8 >= 0.0f) ? (int32_t)(f_q8 + 0.5f) : (int32_t)(f_q8 - 0.5f);
			prev_i = fi;
			prev_q = fq;
		}
		for (k = 0; k < ntaps - 1; ++k) {
			lin_i[k] = lin_i[chunk + k];
			lin_q[k] = lin_q[chunk + k];
		}
		done += chunk;
	}

	for (k = 0; k < ntaps - 1; ++k) {
		int32_t vi = (int32_t)lin_i[k];
		int32_t vq = (int32_t)lin_q[k];
		if (vi > 32767) vi = 32767; else if (vi < -32768) vi = -32768;
		if (vq > 32767) vq = 32767; else if (vq < -32768) vq = -32768;
		state->hist_i[(k + 1) % ntaps] = (int16_t)vi;
		state->hist_q[(k + 1) % ntaps] = (int16_t)vq;
	}
	state->hist_pos  = 0;
	state->phase_acc = ph;
	state->prev_i    = (int32_t)prev_i;
	state->prev_q    = (int32_t)prev_q;
}

static WMSSTV_INLINE float fp_sqrtf_local(float x)
{
	if (x <= 0.0f) return 0.0f;
#if defined(__GNUC__) && defined(__VFP_FP__)
	{
		float r;
		__asm__ ("vsqrt.f32 %0, %1" : "=t"(r) : "t"(x));
		return r;
	}
#else
	/* Fast single-precision sqrt via IEEE-754 initial guess + 2 Newton steps
	 * (zero COREDLL double sqrt() cross-DLL call overhead). */
	{
		union { float f; uint32_t u; } v;
		float g;
		v.f = x;
		v.u = (v.u >> 1) + 0x1FC00000U;
		g = v.f;
		g = 0.5f * (g + x / g);
		g = 0.5f * (g + x / g);
		return g;
	}
#endif
}

static void fp_fft256_mag(const int16_t *pcm_256, uint32_t *mag_128)
{
	float re[256], im[256];
	int i, j, len, half, step;
	if (!pcm_256 || !mag_128) return;
	fp_init_tables();
	for (i = 0; i < 256; ++i) {
		re[i] = (float)pcm_256[i] * g_fp_fft_win[i] * (1.0f / 256.0f);
		im[i] = 0.0f;
	}
	for (i = 1, j = 0; i < 256; ++i) {
		int bit = 128;
		for (; j & bit; bit >>= 1) j ^= bit;
		j ^= bit;
		if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; }
	}
	for (len = 2; len <= 256; len <<= 1) {
		half = len >> 1;
		step = 256 / len;
		for (i = 0; i < 256; i += len) {
			for (j = 0; j < half; ++j) {
				int idx = j * step;
				float wr = g_fp_fft_cos[idx], wi = g_fp_fft_sin[idx];
				float ur = re[i + j], ui = im[i + j];
				float vr = re[i + j + half] * wr - im[i + j + half] * wi;
				float vi = re[i + j + half] * wi + im[i + j + half] * wr;
				re[i + j]        = ur + vr;
				im[i + j]        = ui + vi;
				re[i + j + half] = ur - vr;
				im[i + j + half] = ui - vi;
			}
		}
	}
	for (i = 0; i < 128; ++i) {
		float m = fp_sqrtf_local(re[i] * re[i] + im[i] * im[i]);
		mag_128[i] = (m > 0.0f) ? (uint32_t)m : 0U;
	}
}

#endif /* WMSSTV_DSP_FP_CORE_H */
