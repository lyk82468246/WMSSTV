/*
 * dsp_armv7.c -- ARMv7-A integer SIMD DSP plugin DLL (SMLAD / SMULWB / CLZ / RBIT)
 *
 * Designed for ARMv7 Cortex-A8 (TI AM3715, OMAP3) & Scorpion (QSD8250) on
 * Windows Mobile 6.1/6.5 where scalar VFP Lite is non-pipelined while integer
 * dual-issue ALU + SMLAD (2x 16x16 MAC/cycle) + branchless CLZ CORDIC excel.
 * Kept independent from armv6 so future ARMv7/NEON optimizations can evolve freely.
 *
 * Part of WMSSTV (GPLv2).
 */

#define WMSSTV_SMLAD_USE_RBIT 1
#include "../common/dsp_smlad_core.h"

/* Verify ARMv7 RBIT + SMLAD execution under SEH */
static int armv7_simd_self_test(void)
{
	unsigned int x = 0x12345678U, r = 0U;
	int32_t p1 = (int32_t)((200 << 16) | (100 & 0xFFFF));
	int32_t p2 = (int32_t)((400 << 16) | (300 & 0xFFFF));
	int32_t acc = 1000, res = 0;
	__asm__ volatile ("rbit %0, %1" : "=r"(r) : "r"(x));
	if (r != 0x1E6A2C48U) return 0;
	__asm__ volatile ("smlad %0, %1, %2, %3" : "=r"(res) : "r"(p1), "r"(p2), "r"(acc));
	return (res == 111000) ? 1 : 0;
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
	out_info->vtable.dds_sine_q15      = smlad_dds_sine_q15;
	out_info->vtable.cordic_atan2      = smlad_cordic_atan2_fn;
	out_info->vtable.sstv_fm_demod     = smlad_sstv_fm_demod;
	out_info->vtable.fft256_mag        = smlad_fft256_mag;
	return 1;
}

int __stdcall DllMain(void *hInst, unsigned long reason, void *reserved)
{
	(void)hInst; (void)reason; (void)reserved;
	return 1;
}
