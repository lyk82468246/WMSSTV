/*
 * sstv_modes.cpp -- Standard SSTV mode specifications & BT.601 fixed-point color math
 *
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#include "sstv_modes.h"

static const wmsstv_sstv_mode_spec_t g_sstv_modes[WMSSTV_MODE_COUNT] = {
	/* Martin M1: 4.862 + 4*0.572 + 3*146.432 = 446.446 ms */
	{
		WMSSTV_MODE_MARTIN_M1, WMSSTV_FAMILY_MARTIN, 44U,
		"Martin M1", "martin_m1",
		320U, 256U, 256U, 1U,
		4862U, 572U, 572U, 0U, 146432U, 146432U, 446446U
	},
	/* Martin M2: 4.862 + 4*0.572 + 3*73.216 = 226.798 ms */
	{
		WMSSTV_MODE_MARTIN_M2, WMSSTV_FAMILY_MARTIN, 40U,
		"Martin M2", "martin_m2",
		320U, 256U, 256U, 1U,
		4862U, 572U, 572U, 0U, 73216U, 73216U, 226798U
	},
	/* Scottie S1: 9.0 + 3*1.5 + 3*138.240 = 428.220 ms */
	{
		WMSSTV_MODE_SCOTTIE_S1, WMSSTV_FAMILY_SCOTTIE, 60U,
		"Scottie S1", "scottie_s1",
		320U, 256U, 256U, 1U,
		9000U, 1500U, 1500U, 0U, 138240U, 138240U, 428220U
	},
	/* Scottie S2: 9.0 + 3*1.5 + 3*88.064 = 277.692 ms */
	{
		WMSSTV_MODE_SCOTTIE_S2, WMSSTV_FAMILY_SCOTTIE, 56U,
		"Scottie S2", "scottie_s2",
		320U, 256U, 256U, 1U,
		9000U, 1500U, 1500U, 0U, 88064U, 88064U, 277692U
	},
	/* Robot 36: 9.0 + 3.0 + 88.0 + 4.5 + 1.5 + 44.0 = 150.000 ms */
	{
		WMSSTV_MODE_ROBOT_36, WMSSTV_FAMILY_ROBOT36, 8U,
		"Robot 36", "robot36",
		320U, 240U, 240U, 1U,
		9000U, 3000U, 4500U, 1500U, 88000U, 44000U, 150000U
	},
	/* Robot 72: 9.0 + 3.0 + 138.0 + 2*(4.5 + 1.5 + 69.0) = 300.000 ms */
	{
		WMSSTV_MODE_ROBOT_72, WMSSTV_FAMILY_ROBOT72, 12U,
		"Robot 72", "robot72",
		320U, 240U, 240U, 1U,
		9000U, 3000U, 4500U, 1500U, 138000U, 69000U, 300000U
	},
	/* PD50: 20.0 + 2.080 + 4*91.520 = 388.160 ms (128 sync pairs -> 256 rows) */
	{
		WMSSTV_MODE_PD_50, WMSSTV_FAMILY_PD, 93U,
		"PD50", "pd50",
		320U, 256U, 128U, 2U,
		20000U, 2080U, 0U, 0U, 91520U, 91520U, 388160U
	},
	/* PD90: 20.0 + 2.080 + 4*170.240 = 703.040 ms (128 sync pairs -> 256 rows) */
	{
		WMSSTV_MODE_PD_90, WMSSTV_FAMILY_PD, 99U,
		"PD90", "pd90",
		320U, 256U, 128U, 2U,
		20000U, 2080U, 0U, 0U, 170240U, 170240U, 703040U
	},
	/* PD120: 20.0 + 2.080 + 4*121.600 = 508.480 ms (248 sync pairs -> 496 rows) */
	{
		WMSSTV_MODE_PD_120, WMSSTV_FAMILY_PD, 95U,
		"PD120", "pd120",
		640U, 496U, 248U, 2U,
		20000U, 2080U, 0U, 0U, 121600U, 121600U, 508480U
	},
	/* PD180: 20.0 + 2.080 + 4*183.040 = 754.240 ms (248 sync pairs -> 496 rows) */
	{
		WMSSTV_MODE_PD_180, WMSSTV_FAMILY_PD, 96U,
		"PD180", "pd180",
		640U, 496U, 248U, 2U,
		20000U, 2080U, 0U, 0U, 183040U, 183040U, 754240U
	}
};

static WMSSTV_INLINE uint8_t clamp_u8(int32_t v)
{
	if (v < 0) {
		return 0U;
	}
	if (v > 255) {
		return 255U;
	}
	return (uint8_t)v;
}

extern "C" const wmsstv_sstv_mode_spec_t *wmsstv_sstv_get_mode_spec(wmsstv_sstv_mode_id_t id)
{
	int idx = (int)id;
	if (idx < 0 || idx >= (int)WMSSTV_MODE_COUNT) {
		return NULL;
	}
	return &g_sstv_modes[idx];
}

extern "C" const wmsstv_sstv_mode_spec_t *wmsstv_sstv_find_mode_by_vis(uint8_t vis_code_7bit)
{
	int i;
	uint8_t code = (uint8_t)(vis_code_7bit & 0x7FU);
	for (i = 0; i < (int)WMSSTV_MODE_COUNT; ++i) {
		if (g_sstv_modes[i].vis_code == code) {
			return &g_sstv_modes[i];
		}
	}
	return NULL;
}

extern "C" uint8_t wmsstv_sstv_vis_even_parity(uint8_t vis_code_7bit)
{
	uint8_t v = (uint8_t)(vis_code_7bit & 0x7FU);
	uint8_t ones = 0U;
	int     i;
	for (i = 0; i < 7; ++i) {
		ones ^= (uint8_t)((v >> i) & 1U);
	}
	return ones;
}

extern "C" void wmsstv_rgb_to_ycbcr(
	uint8_t r, uint8_t g, uint8_t b,
	uint8_t *out_y, uint8_t *out_cr, uint8_t *out_cb)
{
	int32_t ri = (int32_t)r;
	int32_t gi = (int32_t)g;
	int32_t bi = (int32_t)b;

	int32_t y  = ( 9798 * ri + 19235 * gi +  3736 * bi + 16384) >> 15;
	int32_t cr = ((16384 * ri - 13719 * gi -  2665 * bi + 16384) >> 15) + 128;
	int32_t cb = ((-5529 * ri - 10855 * gi + 16384 * bi + 16384) >> 15) + 128;

	if (out_y  != NULL) { *out_y  = clamp_u8(y);  }
	if (out_cr != NULL) { *out_cr = clamp_u8(cr); }
	if (out_cb != NULL) { *out_cb = clamp_u8(cb); }
}

extern "C" void wmsstv_ycbcr_to_rgb(
	uint8_t y, uint8_t cr, uint8_t cb,
	uint8_t *out_r, uint8_t *out_g, uint8_t *out_b)
{
	int32_t yi  = (int32_t)y;
	int32_t cri = (int32_t)cr - 128;
	int32_t cbi = (int32_t)cb - 128;

	int32_t r = yi + ((45941 * cri + 16384) >> 15);
	int32_t g = yi - ((11277 * cbi + 23401 * cri + 16384) >> 15);
	int32_t b = yi + ((58065 * cbi + 16384) >> 15);

	if (out_r != NULL) { *out_r = clamp_u8(r); }
	if (out_g != NULL) { *out_g = clamp_u8(g); }
	if (out_b != NULL) { *out_b = clamp_u8(b); }
}
