/*
 * dsp_armv6.c -- ARMv6 integer SIMD DSP plugin DLL (SMLAD / SMULWB / CLZ)
 *
 * Designed for ARM11 / ARMv6 processors (e.g. Samsung S3C6410 ARM1176JZF-S,
 * Qualcomm MSM7200A/7201A/7225/7227 ARM1136EJ-S) on Windows Mobile 5/6 & CE 5.
 * Uses strictly 4-byte aligned LDR + SMLAD (2x 16x16 MAC/cycle) and a 256-byte
 * bit-reversal LUT (no ARMv7-only RBIT instruction). Zero external DLL imports.
 *
 * Part of WMSSTV (GPLv2).
 */

#include "../common/dsp_smlad_core.h"

/* Verify ARMv6 SMLAD + CLZ + SMULWB execution under SEH */
static int armv6_simd_self_test(void)
{
	int32_t p1 = (int32_t)((200 << 16) | (100 & 0xFFFF));
	int32_t p2 = (int32_t)((400 << 16) | (300 & 0xFFFF));
	int32_t acc = 1000, res = 0, lz = 0, wb = 0;
	unsigned int x = 0x00100000U;
	__asm__ volatile ("smlad %0, %1, %2, %3" : "=r"(res) : "r"(p1), "r"(p2), "r"(acc));
	if (res != 111000) return 0;
	__asm__ volatile ("clz %0, %1" : "=r"(lz) : "r"(x));
	if (lz != 11) return 0;
	__asm__ volatile ("smulwb %0, %1, %2" : "=r"(wb) : "r"(65536), "r"(1234));
	return (wb == 1234) ? 1 : 0;
}

__declspec(dllexport) int wmsstv_dsp_query_plugin(WmsstvDspPluginInfo *out_info)
{
	if (!out_info) return 0;
	memset(out_info, 0, sizeof(*out_info));
	out_info->abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->struct_size       = (uint32_t)sizeof(WmsstvDspPluginInfo);
	out_info->required_features = WMSSTV_CPU_FEAT_ARMV6;
	out_info->backend_name      = "armv6_smlad_simd";
	out_info->self_test         = armv6_simd_self_test;
	out_info->vtable.abi_version       = WMSSTV_DSP_ABI_VERSION;
	out_info->vtable.struct_size       = (uint32_t)sizeof(wmsstv_dsp_vtable_t);
	out_info->vtable.backend_name      = "armv6_smlad_simd";
	out_info->vtable.required_features = WMSSTV_CPU_FEAT_ARMV6;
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
