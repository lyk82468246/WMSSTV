/*
 * dsp_x86_fp.cpp -- Win32 x86 reference floating-point plugin DLL (wmsstv_dsp_x86_fp.dll)
 *
 * Shares plugins/common/dsp_fp_core.h with wmsstv_dsp_vfpv2.dll so the host
 * sstv_bench.exe verifies full 10-mode + 20-harsh-channel precision, plugin
 * ABI negotiation, SEH self-test, and hot-swap/fallback paths.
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
	out_info->required_features = WMSSTV_CPU_FEAT_X86_SSE2;
	out_info->backend_name      = "x86_fp_plugin";
	out_info->self_test         = fp_self_test;
	out_info->vtable.abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->vtable.struct_size       = (uint32_t)sizeof(wmsstv_dsp_vtable_t);
	out_info->vtable.backend_name      = "x86_fp_plugin";
	out_info->vtable.required_features = WMSSTV_CPU_FEAT_X86_SSE2;
	out_info->vtable.dds_sine_q15      = fp_dds_sine_q15;
	out_info->vtable.sstv_fm_demod     = fp_sstv_fm_demod;
	out_info->vtable.fft256_mag        = fp_fft256_mag;
	return 1;
}

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved)
{
	(void)hInst; (void)reason; (void)reserved;
	return TRUE;
}
