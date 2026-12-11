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

#define WMSSTV_DSP_ABI_VERSION 1U

/* CPU / ISA capability bitmask */
#define WMSSTV_CPU_FEAT_NONE      0x00000000U
#define WMSSTV_CPU_FEAT_ARMV4I    0x00000001U
#define WMSSTV_CPU_FEAT_ARMV5TE   0x00000002U
#define WMSSTV_CPU_FEAT_WMMX      0x00000004U
#define WMSSTV_CPU_FEAT_VFPV2     0x00000008U
#define WMSSTV_CPU_FEAT_ARMV7     0x00000010U
#define WMSSTV_CPU_FEAT_X86_SSE2  0x00000100U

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

/* Fixed-point quadrature FM discriminator (cross/dot approximation, Q15). */
typedef void (*wmsstv_dsp_fm_demod_q15_fn)(
	const int16_t *in_i,
	const int16_t *in_q,
	int32_t        num_samples,
	int16_t       *prev_i,
	int16_t       *prev_q,
	int16_t       *out_freq);

/* Versioned DSP dispatch table */
typedef struct wmsstv_dsp_vtable_t {
	uint32_t                   abi_version;
	uint32_t                   struct_size;
	const char                *backend_name;
	uint32_t                   required_features;
	wmsstv_dsp_fir_q15_fn      fir_q15;
	wmsstv_dsp_goertzel_q15_fn goertzel_q15;
	wmsstv_dsp_nco_mix_q15_fn  nco_mix_q15;
	wmsstv_dsp_fm_demod_q15_fn fm_demod_q15;
} wmsstv_dsp_vtable_t;

/* Plugin DLL entry point signature: returns 1 on success, 0 on incompatible/error. */
typedef int (*wmsstv_dsp_plugin_query_fn)(wmsstv_dsp_vtable_t *out_table);

#define WMSSTV_DSP_PLUGIN_EXPORT_NAME "wmsstv_dsp_plugin_query"

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_DSP_ABI_H */
