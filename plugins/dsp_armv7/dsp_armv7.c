/*
 * dsp_armv7.c -- Experimental ARMv7-A + VFPv3-D16 (softfp) CeGCC plugin DLL
 *
 * Build flags (see scripts/build_plugins_cegcc.sh):
 *   -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -O3 -shared
 *   -Wl,--subsystem,wince:5.00
 *
 * Strictly restricted to d0-d15 (-mfpu=vfpv3-d16) for Windows Mobile 6 (CE 5.2)
 * lazy context-switch safety (QSD8250 / HTC HD2, Cortex-A8).
 * Never statically linked with MSVC objects.
 * Part of WMSSTV (GPLv2).
 */

#include "../common/dsp_fp_core.h"
#include <windows.h>

static int armv7_vfp_self_test(void)
{
	/* Verify both VFP single-precision math and ARMv7 instruction execution */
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

BOOL WINAPI DllMain(HANDLE hInst, DWORD reason, LPVOID reserved)
{
	(void)hInst; (void)reason; (void)reserved;
	return TRUE;
}
