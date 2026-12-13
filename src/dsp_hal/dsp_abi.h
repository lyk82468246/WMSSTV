/*
 * dsp_abi.h -- Pure extern "C" DSP kernel ABI for baseline & optional plugin DLLs
 *
 * Rules:
 * - Main EXE always provides the generic fixed-point C baseline (ARMV4I safe).
 * - Optional ISA acceleration plugins (ARMv5TE/WMMX, VFPv2, experimental ARMv7)
 *   are standalone DLLs loaded dynamically via LoadLibrary/GetProcAddress and
 *   NEVER statically linked across MSVC/CeGCC boundaries.
 * - Any CeGCC plugin DLL must be built with -mfloat-abi=softfp and restrict
 *   VFP register usage to VFPv2 (d0-d15) on Windows Mobile 6.
 *
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_DSP_ABI_H
#define WMSSTV_DSP_ABI_H

#include "../common/compat_types.h"

WMSSTV_EXTERN_C_BEGIN

#define WMSSTV_DSP_ABI_VERSION 3U

/* CPU / ISA capability bitmask */
#define WMSSTV_CPU_FEAT_NONE      0x00000000U
#define WMSSTV_CPU_FEAT_ARMV4I    0x00000001U
#define WMSSTV_CPU_FEAT_ARMV5TE   0x00000002U
#define WMSSTV_CPU_FEAT_WMMX      0x00000004U
#define WMSSTV_CPU_FEAT_VFPV2     0x00000008U
#define WMSSTV_CPU_FEAT_ARMV7     0x00000010U
#define WMSSTV_CPU_FEAT_ARMV6     0x00000020U
#define WMSSTV_CPU_FEAT_X86_SSE2  0x00000100U

/* Maximum FIR tap count supported by inline SSTV baseband FM demodulator state */
#define WMSSTV_FM_DEMOD_MAX_TAPS  64

/* Pure-C state structure for quadrature downconvert + LPF + CORDIC FM demod */
typedef struct wmsstv_fm_demod_state_t {
	uint32_t sample_rate;
	int32_t  center_freq_hz;
	uint32_t phase_acc;
	uint32_t phase_inc;
	int32_t  num_taps;
	int32_t  hist_pos;
	int16_t  taps_q15[WMSSTV_FM_DEMOD_MAX_TAPS];
	int16_t  hist_i[WMSSTV_FM_DEMOD_MAX_TAPS];
	int16_t  hist_q[WMSSTV_FM_DEMOD_MAX_TAPS];
	int32_t  prev_i;
	int32_t  prev_q;
} wmsstv_fm_demod_state_t;

/* Fixed-point Q15 FIR filter: out[n] = clamp16(sum_{k=0}^{num_taps-1} in[n+k] * taps[k] >> 15).
 * Caller ensures `in` has at least (num_samples + num_taps - 1) samples. */
typedef void (*wmsstv_dsp_fir_q15_fn)(
	const int16_t *in,
	const int16_t *taps,
	int32_t        num_taps,
	int16_t       *out,
	int32_t        num_samples);

/* Fixed-point Goertzel magnitude-squared estimator (Q14 coeff = round(2*cos(w)*16384)). */
typedef int32_t (*wmsstv_dsp_goertzel_q15_fn)(
	const int16_t *in,
	int32_t        num_samples,
	int32_t        coeff_q14);

/* Fixed-point complex NCO quadrature mixer (Q15 input -> Q15 I/Q baseband). */
typedef void (*wmsstv_dsp_nco_mix_q15_fn)(
	const int16_t *in,
	int32_t        num_samples,
	uint32_t      *phase_acc,
	uint32_t       phase_inc,
	int16_t       *out_i,
	int16_t       *out_q);

/* Legacy quadrature FM discriminator (Q15 cross-product). */
typedef void (*wmsstv_dsp_fm_demod_q15_fn)(
	const int16_t *in_i,
	const int16_t *in_q,
	int32_t        num_samples,
	int16_t       *prev_i,
	int16_t       *prev_q,
	int16_t       *out_freq);

/* Fixed-point DDS sine generator: 32-bit phase accumulator + interpolated Q15 LUT. */
typedef void (*wmsstv_dsp_dds_sine_q15_fn)(
	uint32_t *phase_acc,
	uint32_t  phase_inc,
	int16_t   gain_q15,
	int16_t  *out,
	int32_t   num_samples);

/* Fixed-point 16-iteration CORDIC atan2(y, x).
 * Returns angle in Q15 radians/pi: [-32768, +32767] representing [-pi, +pi). */
typedef int16_t (*wmsstv_dsp_cordic_atan2_fn)(int32_t y, int32_t x);

/* Full SSTV quadrature downconverter (center_freq_hz) + symmetric Q15 LPF FIR +
 * conjugate-product CORDIC atan2 FM discriminator.
 * Outputs instantaneous frequency in Q8 fixed-point Hz (value = Hz * 256). */
typedef void (*wmsstv_dsp_sstv_fm_demod_fn)(
	wmsstv_fm_demod_state_t *state,
	const int16_t           *pcm_in,
	int32_t                 *freq_out_q8,
	int32_t                  num_samples);

/* 256-point Hann-windowed real FFT magnitude spectrum (128 positive-freq bins). */
typedef void (*wmsstv_dsp_fft256_mag_fn)(
	const int16_t *pcm_256,
	uint32_t      *mag_128);

/* Versioned DSP dispatch table */
typedef struct wmsstv_dsp_vtable_t {
	uint32_t                    abi_version;
	uint32_t                    struct_size;
	const char                 *backend_name;
	uint32_t                    required_features;
	wmsstv_dsp_fir_q15_fn       fir_q15;
	wmsstv_dsp_goertzel_q15_fn  goertzel_q15;
	wmsstv_dsp_nco_mix_q15_fn   nco_mix_q15;
	wmsstv_dsp_fm_demod_q15_fn  fm_demod_q15;
	wmsstv_dsp_dds_sine_q15_fn  dds_sine_q15;
	wmsstv_dsp_cordic_atan2_fn  cordic_atan2;
	wmsstv_dsp_sstv_fm_demod_fn sstv_fm_demod;
	wmsstv_dsp_fft256_mag_fn    fft256_mag;
} wmsstv_dsp_vtable_t;

/* SEH-guarded self-test exported by plugin DLL (returns 1 if target ISA works & result matches). */
typedef int (*wmsstv_dsp_self_test_fn)(void);

typedef struct WmsstvDspPluginInfo {
	uint32_t                abi_version;
	uint32_t                struct_size;
	uint32_t                required_features;
	const char             *backend_name;
	wmsstv_dsp_self_test_fn self_test;
	wmsstv_dsp_vtable_t     vtable;
} WmsstvDspPluginInfo;

/* Helper to initialize a wmsstv_fm_demod_state_t with a Blackman-windowed LPF
 * tuned for SSTV (center_freq_hz = 1700, passband covering 1000..2400 Hz). */
void wmsstv_fm_demod_state_init(
	wmsstv_fm_demod_state_t *state,
	uint32_t                 sample_rate,
	int32_t                  center_freq_hz,
	int32_t                  lpf_cutoff_hz);

void wmsstv_fm_demod_state_reset(wmsstv_fm_demod_state_t *state);

/* Plugin DLL entry point signature: returns 1 on success, 0 on incompatible/error. */
typedef int (*wmsstv_dsp_query_plugin_fn)(WmsstvDspPluginInfo *out_info);

#define WMSSTV_DSP_QUERY_EXPORT_NAME "wmsstv_dsp_query_plugin"

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_DSP_ABI_H */
