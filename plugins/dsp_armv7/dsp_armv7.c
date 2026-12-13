/*
 * dsp_armv7.c -- ARMv7-A + VFPv3-D16 (softfp) CeGCC plugin DLL
 *
 * Build flags (see scripts/build_plugins_cegcc.sh):
 *   -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -mword-relocations
 *   -fno-math-errno -fno-zero-initialized-in-bss -fno-builtin -O3 -shared -nostdlib
 *   -Wl,--entry=DllMain -Wl,--subsystem,wince:5.00
 *
 * Strictly restricted to d0-d15 (-mfpu=vfpv3-d16) for Windows Mobile 6 (CE 5.2)
 * lazy context-switch safety (QSD8250 / HTC HD2, Cortex-A8).
 * Zero external DLL imports & zero .bss section for WM 6.1/6.5 Slot-60/61 loader.
 * Part of WMSSTV (GPLv2).
 */

#include "../../src/common/compat_types.h"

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

double sin(double x) { return v7_sin_rad(x); }
double cos(double x) { return v7_sin_rad(x + 1.57079632679489661923); }

#define _MATH_H_
#define _INC_MATH
#include "../common/dsp_fp_core.h"

static int armv7_vfp_self_test(void)
{
	if (!fp_self_test()) {
		return 0;
	}
#if defined(__GNUC__) && defined(__ARM_ARCH_7A__)
	{
		unsigned int x = 0x12345678U;
		unsigned int r = 0U;
		__asm__ volatile ("rbit %0, %1" : "=r"(r) : "r"(x));
		if (r != 0x1E6A2C48U) {
			return 0;
		}
	}
#endif
	return 1;
}

__declspec(dllexport) int wmsstv_dsp_query_plugin(WmsstvDspPluginInfo *out_info)
{
	if (!out_info) return 0;
	memset(out_info, 0, sizeof(*out_info));
	out_info->abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->struct_size       = (uint32_t)sizeof(WmsstvDspPluginInfo);
	out_info->required_features = WMSSTV_CPU_FEAT_ARMV7 | WMSSTV_CPU_FEAT_VFPV2;
	out_info->backend_name      = "armv7_vfpv3_d16";
	out_info->self_test         = armv7_vfp_self_test;
	out_info->vtable.abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->vtable.struct_size       = (uint32_t)sizeof(wmsstv_dsp_vtable_t);
	out_info->vtable.backend_name      = "armv7_vfpv3_d16";
	out_info->vtable.required_features = WMSSTV_CPU_FEAT_ARMV7 | WMSSTV_CPU_FEAT_VFPV2;
	out_info->vtable.dds_sine_q15      = fp_dds_sine_q15;
	out_info->vtable.sstv_fm_demod     = fp_sstv_fm_demod;
	out_info->vtable.fft256_mag        = fp_fft256_mag;
	return 1;
}

int __stdcall DllMain(void *hInst, unsigned long reason, void *reserved)
{
	(void)hInst; (void)reason; (void)reserved;
	return 1;
}
