/*
 * sstv_image.h -- 32 MB Slot-0 safe SSTV image loader, scaler, test card,
 *                 bitmap callsign overlay, and PNG writer
 *
 * All large source image buffers are routed through wmsstv_large_alloc() so
 * decoding multi-megapixel photos on WinCE/WM lands in 0x42000000+ shared
 * memory and is freed immediately after scaling to the target SSTV mode.
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_SSTV_IMAGE_H
#define WMSSTV_SSTV_IMAGE_H

#include "../../common/compat_types.h"
#include <stddef.h>

WMSSTV_EXTERN_C_BEGIN

#define WMSSTV_OVERLAY_MAX_TEXT 48

/* TX image aspect-ratio scaling modes */
#define WMSSTV_IMG_FIT_LETTERBOX 0  /* Preserve aspect ratio + black bars */
#define WMSSTV_IMG_FIT_CROP      1  /* Preserve aspect ratio + center crop (default) */
#define WMSSTV_IMG_FIT_STRETCH   2  /* Stretch to fill target SSTV resolution */

typedef struct wmsstv_overlay_cfg_t {
	int  enabled;
	char callsign[WMSSTV_OVERLAY_MAX_TEXT];
	char subtitle[WMSSTV_OVERLAY_MAX_TEXT];
	int  draw_banner;  /* Darken top/bottom strip behind text */
} wmsstv_overlay_cfg_t;

/* Populate default overlay settings (enabled, callsign="N0CALL", subtitle="WMSSTV"). */
void wmsstv_overlay_defaults(wmsstv_overlay_cfg_t *cfg);

/* Load JPEG/PNG/BMP from Unicode file path via large_alloc + stb_image,
 * aspect-preserving scale to dst_w x dst_h RGB24 (`crop_fill`: 1=center crop,
 * 0=letterbox black bars), and immediately release source image memory.
 * Returns 1 on success, 0 on failure. */
int wmsstv_img_load_and_fit_w(
	const wchar_t *file_path,
	uint8_t       *dst_rgb,
	uint16_t       dst_w,
	uint16_t       dst_h,
	int            crop_fill);

/* Resize an in-memory RGB24 image with fixed-point bilinear filtering. */
void wmsstv_img_scale_fit(
	const uint8_t *src_rgb,
	uint16_t       src_w,
	uint16_t       src_h,
	uint8_t       *dst_rgb,
	uint16_t       dst_w,
	uint16_t       dst_h,
	int            crop_fill);

/* Save an RGB24 buffer as PNG to a Unicode file path. Returns 1 on success. */
int wmsstv_img_save_png_w(
	const wchar_t *file_path,
	const uint8_t *rgb,
	uint16_t       width,
	uint16_t       height);

/* Build `<exe_dir>\SavedSSTV\SSTV_YYYYMMDD_HHMMSS_<mode>.png` (creating dir).
 * Returns 1 on success, 0 on failure. */
int wmsstv_img_build_saved_path_w(
	wchar_t    *out_path,
	size_t      max_chars,
	const char *mode_short_name);

/* Generate a high-visibility built-in SSTV QSL test card (color bars + gray + ticks). */
void wmsstv_img_generate_test_card(
	uint8_t  *dst_rgb,
	uint16_t  width,
	uint16_t  height);

/* Draw ASCII text using built-in 8x8 bitmap font with optional 1px black outline. */
void wmsstv_img_draw_text(
	uint8_t    *rgb,
	uint16_t    width,
	uint16_t    height,
	int         x,
	int         y,
	const char *text,
	int         scale,
	uint8_t     fg_r,
	uint8_t     fg_g,
	uint8_t     fg_b,
	int         outline);

/* Apply callsign (top) and subtitle (bottom) overlay onto an RGB24 frame. */
void wmsstv_img_apply_overlay(
	uint8_t                    *rgb,
	uint16_t                    width,
	uint16_t                    height,
	const wmsstv_overlay_cfg_t *cfg);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_SSTV_IMAGE_H */
