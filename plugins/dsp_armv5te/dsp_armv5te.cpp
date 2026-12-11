/*
 * dsp_armv5te.cpp -- ARMv5TE DSP acceleration plugin DLL (wmsstv_dsp_armv5te.dll)
 *
 * Uses ARMv5TE SMULBB/SMLABB/SMULWB/QADD assembly kernels for:
 *   - dds_sine_q15
 *   - sstv_fm_demod (contiguous block downconvert + 4x-unrolled SMLABB dual-channel FIR + CORDIC)
 *   - fft256_mag (single-cycle SMULWB butterflies)
 *
 * Compiled with VS2008 ARMV4I + /QRarch5t /Ot /MT + /SUBSYSTEM:WINDOWSCE,5.00.
 * Zero MSVCR90.dll dependency (COREDLL.dll only).
 * Part of WMSSTV (GPLv2).
 */

#include "../../src/dsp_hal/dsp_abi.h"
#include <windows.h>
#include <math.h>

extern "C" {
int  armv5te_self_test_asm(void);
void armv5te_dot_iq_asm(const int16_t *in_i, const int16_t *in_q,
	const int16_t *taps, int32_t ntaps, int32_t *out_iq);
void armv5te_fft_btr_asm(int32_t *re, int32_t *im, int32_t half,
	const int16_t *wr_ptr, const int16_t *wi_ptr, int32_t step);
}

static int16_t g_sin_1024[1024];
static int16_t g_fft_cos[128];
static int16_t g_fft_sin[128];
static int16_t g_fft_win[256];
static int     g_tables_init = 0;

static void init_tables(void)
{
	int i;
	if (g_tables_init) return;
	for (i = 0; i < 1024; ++i) {
		double a = 6.28318530717958647692 * (double)i / 1024.0;
		double s = sin(a) * 32767.0;
		g_sin_1024[i] = (int16_t)((s >= 0.0) ? (s + 0.5) : (s - 0.5));
	}
	for (i = 0; i < 128; ++i) {
		double a = -6.28318530717958647692 * (double)i / 256.0;
		g_fft_cos[i] = (int16_t)(cos(a) * 32767.0);
		g_fft_sin[i] = (int16_t)(sin(a) * 32767.0);
	}
	for (i = 0; i < 256; ++i) {
		double w = 0.5 * (1.0 - cos(6.28318530717958647692 * (double)i / 255.0));
		g_fft_win[i] = (int16_t)(w * 32767.0);
	}
	g_tables_init = 1;
}

static WMSSTV_INLINE int16_t lut_sin_q15(uint32_t phase)
{
	uint32_t idx0 = phase >> 22;
	uint32_t frac = (phase >> 14) & 0xFFU;
	int32_t s0 = g_sin_1024[idx0];
	int32_t s1 = g_sin_1024[(idx0 + 1U) & 1023U];
	return (int16_t)(s0 + (((s1 - s0) * (int32_t)frac) >> 8));
}

static const int16_t g_cordic_atan[16] = {
	8192, 4836, 2555, 1297, 651, 326, 163, 81, 41, 20, 10, 5, 3, 1, 1, 0
};

static int16_t armv5te_cordic_atan2(int32_t y, int32_t x)
{
	int32_t angle = 0;
	int k;
	if (x == 0 && y == 0) return 0;
	while ((x > 0x0FFFFFFF) || (x < -0x0FFFFFFF) || (y > 0x0FFFFFFF) || (y < -0x0FFFFFFF)) {
		x >>= 1; y >>= 1;
	}
	if (x < 0) {
		if (y >= 0) { int32_t tx = x; x = y; y = -tx; angle = 16384; }
		else        { int32_t tx = x; x = -y; y = tx; angle = -16384; }
	}
	for (k = 0; k < 15; ++k) {
		int32_t nx, ny;
		if (y > 0) { nx = x + (y >> k); ny = y - (x >> k); angle += g_cordic_atan[k]; }
		else       { nx = x - (y >> k); ny = y + (x >> k); angle -= g_cordic_atan[k]; }
		x = nx; y = ny;
	}
	if (angle > 32767) return 32767;
	if (angle < -32768) return -32768;
	return (int16_t)angle;
}

static void armv5te_dds_sine_q15(uint32_t *phase_acc, uint32_t phase_inc, int16_t gain_q15,
	int16_t *out, int32_t num_samples)
{
	uint32_t ph;
	int32_t n;
	if (!phase_acc || !out || num_samples <= 0) return;
	init_tables();
	ph = *phase_acc;
	for (n = 0; n < num_samples; ++n) {
		int32_t v = ((int32_t)lut_sin_q15(ph) * (int32_t)gain_q15) >> 15;
		out[n] = (int16_t)v;
		ph += phase_inc;
	}
	*phase_acc = ph;
}

static void armv5te_sstv_fm_demod(
	wmsstv_fm_demod_state_t *state,
	const int16_t           *pcm_in,
	int32_t                 *freq_out_q8,
	int32_t                  num_samples)
{
	int16_t lin_i[WMSSTV_FM_DEMOD_MAX_TAPS + 64];
	int16_t lin_q[WMSSTV_FM_DEMOD_MAX_TAPS + 64];
	int32_t ntaps, hpos, prev_i, prev_q, center_q8, done = 0;
	uint32_t ph, pinc;
	int64_t fs;
	int32_t k;

	if (!state || !pcm_in || !freq_out_q8 || num_samples <= 0) return;
	ntaps = state->num_taps;
	if (ntaps <= 0 || ntaps > WMSSTV_FM_DEMOD_MAX_TAPS) return;
	init_tables();

	hpos = state->hist_pos;
	ph = state->phase_acc;
	pinc = state->phase_inc;
	prev_i = state->prev_i;
	prev_q = state->prev_q;
	center_q8 = state->center_freq_hz << 8;
	fs = (int64_t)state->sample_rate;

	/* Unpack circular delay line chronologically into lin_i/q[0 .. ntaps-2] */
	for (k = 0; k < ntaps - 1; ++k) {
		int32_t idx = (hpos + 1 + k) % ntaps;
		lin_i[k] = state->hist_i[idx];
		lin_q[k] = state->hist_q[idx];
	}

	while (done < num_samples) {
		int32_t chunk = num_samples - done;
		int32_t n;
		if (chunk > 64) chunk = 64;

		for (n = 0; n < chunk; ++n) {
			int32_t x = (int32_t)pcm_in[done + n];
			int32_t c = (int32_t)lut_sin_q15(ph + 0x40000000U);
			int32_t sn = (int32_t)lut_sin_q15(ph);
			lin_i[ntaps - 1 + n] = (int16_t)((x * c) >> 15);
			lin_q[ntaps - 1 + n] = (int16_t)((x * (-sn)) >> 15);
			ph += pinc;
		}
		for (n = 0; n < chunk; ++n) {
			int32_t iq[2];
			int32_t fi, fq, dot32, cross32;
			int64_t dot64, cross64;
			int16_t ang;
			armv5te_dot_iq_asm(lin_i + n, lin_q + n, state->taps_q15, ntaps, iq);
			fi = iq[0]; fq = iq[1];
			dot64   = (int64_t)fi * (int64_t)prev_i + (int64_t)fq * (int64_t)prev_q;
			cross64 = (int64_t)fq * (int64_t)prev_i - (int64_t)fi * (int64_t)prev_q;
			dot32   = (int32_t)(dot64 >> 10);
			cross32 = (int32_t)(cross64 >> 10);
			ang = armv5te_cordic_atan2(cross32, dot32);
			freq_out_q8[done + n] = center_q8 + (int32_t)(((int64_t)ang * fs) >> 8);
			prev_i = fi; prev_q = fq;
		}
		for (k = 0; k < ntaps - 1; ++k) {
			lin_i[k] = lin_i[chunk + k];
			lin_q[k] = lin_q[chunk + k];
		}
		done += chunk;
	}

	/* Repack tail chronologically so switching back to generic is seamless */
	for (k = 0; k < ntaps - 1; ++k) {
		state->hist_i[(k + 1) % ntaps] = lin_i[k];
		state->hist_q[(k + 1) % ntaps] = lin_q[k];
	}
	state->hist_pos  = 0;
	state->phase_acc = ph;
	state->prev_i    = prev_i;
	state->prev_q    = prev_q;
}

static void armv5te_fft256_mag(const int16_t *pcm_256, uint32_t *mag_128)
{
	int32_t re[256], im[256];
	int i, j, len, half, step;
	if (!pcm_256 || !mag_128) return;
	init_tables();
	for (i = 0; i < 256; ++i) {
		re[i] = ((int32_t)pcm_256[i] * (int32_t)g_fft_win[i]) >> 15;
		im[i] = 0;
	}
	for (i = 1, j = 0; i < 256; ++i) {
		int bit = 128;
		for (; j & bit; bit >>= 1) j ^= bit;
		j ^= bit;
		if (i < j) { int32_t t = re[i]; re[i] = re[j]; re[j] = t; }
	}
	for (len = 2; len <= 256; len <<= 1) {
		half = len >> 1;
		step = 256 / len;
		for (i = 0; i < 256; i += len) {
			armv5te_fft_btr_asm(re + i, im + i, half, g_fft_cos, g_fft_sin, step);
		}
	}
	for (i = 0; i < 128; ++i) {
		int32_t ar = re[i] < 0 ? -re[i] : re[i];
		int32_t ai = im[i] < 0 ? -im[i] : im[i];
		mag_128[i] = (uint32_t)((ar > ai) ? (ar + (ai >> 1)) : (ai + (ar >> 1)));
	}
}

extern "C" int wmsstv_dsp_query_plugin(WmsstvDspPluginInfo *out_info)
{
	if (!out_info) return 0;
	memset(out_info, 0, sizeof(*out_info));
	out_info->abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->struct_size       = (uint32_t)sizeof(WmsstvDspPluginInfo);
	out_info->required_features = WMSSTV_CPU_FEAT_ARMV5TE;
	out_info->backend_name      = "armv5te_asm_dsp";
	out_info->self_test         = armv5te_self_test_asm;
	out_info->vtable.abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->vtable.struct_size       = (uint32_t)sizeof(wmsstv_dsp_vtable_t);
	out_info->vtable.backend_name      = "armv5te_asm_dsp";
	out_info->vtable.required_features = WMSSTV_CPU_FEAT_ARMV5TE;
	out_info->vtable.dds_sine_q15      = armv5te_dds_sine_q15;
	out_info->vtable.cordic_atan2      = armv5te_cordic_atan2;
	out_info->vtable.sstv_fm_demod     = armv5te_sstv_fm_demod;
	out_info->vtable.fft256_mag        = armv5te_fft256_mag;
	return 1;
}

BOOL WINAPI DllMain(HANDLE hInst, DWORD reason, LPVOID reserved)
{
	(void)hInst; (void)reason; (void)reserved;
	return TRUE;
}
