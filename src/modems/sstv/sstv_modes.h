/*
 * sstv_modes.h -- Standard SSTV mode specifications (Dayton Paper / JL Barber N7CXI)
 *
 * Covers 10 core modes:
 *   Martin M1 (VIS 44), Martin M2 (VIS 40),
 *   Scottie S1 (VIS 60), Scottie S2 (VIS 56),
 *   Robot 36 (VIS 8), Robot 72 (VIS 12),
 *   PD50 (VIS 93), PD90 (VIS 99), PD120 (VIS 95), PD180 (VIS 96).
 *
 * All timings are exact integer microseconds (zero floating-point drift).
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_SSTV_MODES_H
#define WMSSTV_SSTV_MODES_H

#include "../../common/compat_types.h"

WMSSTV_EXTERN_C_BEGIN

#define WMSSTV_SSTV_MAX_WIDTH   640
#define WMSSTV_SSTV_MAX_HEIGHT  496

/* Standard SSTV frequencies (Hz) */
#define WMSSTV_FREQ_VIS_ONE     1100
#define WMSSTV_FREQ_SYNC        1200
#define WMSSTV_FREQ_VIS_ZERO    1300
#define WMSSTV_FREQ_BLACK       1500
#define WMSSTV_FREQ_MID         1900
#define WMSSTV_FREQ_LEADER      1900
#define WMSSTV_FREQ_WHITE       2300
#define WMSSTV_FREQ_CENTER      1700
#define WMSSTV_FREQ_RANGE       800  /* 2300 - 1500 */

/* Calibration header timings (microseconds) */
#define WMSSTV_HDR_LEADER1_US   300000U
#define WMSSTV_HDR_BREAK_US     10000U
#define WMSSTV_HDR_LEADER2_US   300000U
#define WMSSTV_HDR_VIS_BIT_US   30000U

typedef enum wmsstv_sstv_mode_id_t {
	WMSSTV_MODE_UNKNOWN    = -1,
	WMSSTV_MODE_MARTIN_M1  = 0,
	WMSSTV_MODE_MARTIN_M2  = 1,
	WMSSTV_MODE_SCOTTIE_S1 = 2,
	WMSSTV_MODE_SCOTTIE_S2 = 3,
	WMSSTV_MODE_ROBOT_36   = 4,
	WMSSTV_MODE_ROBOT_72   = 5,
	WMSSTV_MODE_PD_50      = 6,
	WMSSTV_MODE_PD_90      = 7,
	WMSSTV_MODE_PD_120     = 8,
	WMSSTV_MODE_PD_180     = 9,
	WMSSTV_MODE_COUNT      = 10
} wmsstv_sstv_mode_id_t;

typedef enum wmsstv_sstv_family_t {
	WMSSTV_FAMILY_MARTIN   = 0,
	WMSSTV_FAMILY_SCOTTIE  = 1,
	WMSSTV_FAMILY_ROBOT36  = 2,
	WMSSTV_FAMILY_ROBOT72  = 3,
	WMSSTV_FAMILY_PD       = 4
} wmsstv_sstv_family_t;

typedef struct wmsstv_sstv_mode_spec_t {
	wmsstv_sstv_mode_id_t id;
	wmsstv_sstv_family_t  family;
	uint8_t               vis_code;       /* 7-bit VIS code (0..127) */
	const char           *name;           /* Human-readable name */
	const char           *short_name;     /* Filename-friendly lowercase slug */
	uint16_t              width;          /* Pixels per row */
	uint16_t              height;         /* Total output RGB rows */
	uint16_t              sync_lines;     /* Number of periodic scanline groups (height/2 for PD) */
	uint8_t               rows_per_sync;  /* 1 for Martin/Scottie/Robot, 2 for PD */
	uint32_t              sync_us;        /* Line sync pulse duration (us) */
	uint32_t              porch_us;       /* Sync porch duration (us) */
	uint32_t              sep_us;         /* Colour separator pulse duration (us) */
	uint32_t              sep_porch_us;   /* Robot separator porch (1900 Hz, us) */
	uint32_t              scan_y_us;      /* Primary colour/Y scan duration (us) */
	uint32_t              scan_c_us;      /* Chroma scan duration (us; equals scan_y_us for RGB/PD) */
	uint32_t              line_period_us; /* Exact sync-to-sync period (us) */
} wmsstv_sstv_mode_spec_t;

/* Lookup mode specification by mode ID or 7-bit VIS code. Returns NULL if invalid. */
const wmsstv_sstv_mode_spec_t *wmsstv_sstv_get_mode_spec(wmsstv_sstv_mode_id_t id);
const wmsstv_sstv_mode_spec_t *wmsstv_sstv_find_mode_by_vis(uint8_t vis_code_7bit);

/* Compute even parity bit (0 or 1) for a 7-bit VIS code so total 1-bits across 8 bits is even. */
uint8_t wmsstv_sstv_vis_even_parity(uint8_t vis_code_7bit);

/* Full-range ITU-R BT.601 fixed-point RGB <-> YCbCr (Cr = R-Y, Cb = B-Y, all 0..255). */
void wmsstv_rgb_to_ycbcr(uint8_t r, uint8_t g, uint8_t b, uint8_t *out_y, uint8_t *out_cr, uint8_t *out_cb);
void wmsstv_ycbcr_to_rgb(uint8_t y, uint8_t cr, uint8_t cb, uint8_t *out_r, uint8_t *out_g, uint8_t *out_b);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_SSTV_MODES_H */
