/*
 * dsp_vfpv2.cpp -- Hardware VFPv2 acceleration plugin DLL (wmsstv_dsp_vfpv2.dll)
 *
 * Compiled with VS2008 ARMV4I + /QRarch5t /QRfpe- /Ot /MT + /SUBSYSTEM:WINDOWSCE,5.00
 * (Microsoft KB947894). Strictly uses VFPv2 s0-s31 / d0-d15 registers only.
 * Protected by host Win32 SEH probe on load.
 * Part of WMSSTV (GPLv2).
 */

#include "../common/dsp_fp_core.h"
#include <windows.h>

extern "C" int wmsstv_dsp_query_plugin(WmsstvDspPluginInfo *out_info)
{
	if (!out_info) return 0;
	memset(out_info, 0, sizeof(*out_info));
	out_info->abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->struct_size       = (uint32_t)sizeof(WmsstvDspPluginInfo);
	out_info->required_features = WMSSTV_CPU_FEAT_VFPV2;
	out_info->backend_name      = "vfpv2_hw_float";
	out_info->self_test         = fp_self_test;
	out_info->vtable.abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->vtable.struct_size       = (uint32_t)sizeof(wmsstv_dsp_vtable_t);
	out_info->vtable.backend_name      = "vfpv2_hw_float";
	out_info->vtable.required_features = WMSSTV_CPU_FEAT_VFPV2;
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
