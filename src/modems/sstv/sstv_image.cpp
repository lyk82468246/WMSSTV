/*
 * sstv_image.cpp -- 32 MB Slot-0 safe SSTV image loader, scaler, test card,
 *                   bitmap callsign overlay, and PNG writer
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#include "sstv_image.h"
#include "sstv_font8x8.h"
#include "../../platform/large_alloc.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_MALLOC(sz)           wmsstv_large_alloc(sz)
#define STBI_REALLOC(p, newsz)    wmsstv_large_realloc((p), (newsz))
#define STBI_FREE(p)              wmsstv_large_free(p)

#define STBI_WRITE_NO_STDIO
#define STBIW_MALLOC(sz)          wmsstv_large_alloc(sz)
#define STBIW_REALLOC(p, newsz)   wmsstv_large_realloc((p), (newsz))
#define STBIW_FREE(p)             wmsstv_large_free(p)

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4100 4127 4244 4267 4310 4996)
#endif
#define STB_IMAGE_IMPLEMENTATION
#include "../../../third_party/stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../../third_party/stb/stb_image_write.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

extern "C" void wmsstv_overlay_defaults(wmsstv_overlay_cfg_t *cfg)
{
	if (cfg == NULL) return;
	memset(cfg, 0, sizeof(*cfg));
	cfg->enabled = 1;
	strncpy(cfg->callsign, "N0CALL", WMSSTV_OVERLAY_MAX_TEXT - 1);
	strncpy(cfg->subtitle, "WMSSTV", WMSSTV_OVERLAY_MAX_TEXT - 1);
	cfg->draw_banner = 1;
}

extern "C" void wmsstv_img_scale_fit(
	const uint8_t *src_rgb, uint16_t src_w, uint16_t src_h,
	uint8_t *dst_rgb, uint16_t dst_w, uint16_t dst_h, int crop_fill)
{
	uint32_t dx, dy, ox = 0U, oy = 0U, rw = dst_w, rh = dst_h;
	int32_t sx0 = 0, sy0 = 0, sw = (int32_t)src_w, sh = (int32_t)src_h;
	uint64_t lhs, rhs;

	if (!src_rgb || !dst_rgb || src_w == 0 || src_h == 0 || dst_w == 0 || dst_h == 0) {
		return;
	}
	memset(dst_rgb, 0, (size_t)dst_w * (size_t)dst_h * 3U);

	lhs = (uint64_t)src_w * (uint64_t)dst_h;
	rhs = (uint64_t)dst_w * (uint64_t)src_h;
	if (crop_fill == WMSSTV_IMG_FIT_STRETCH) {
		/* Stretch full source directly into full destination (ox=0, oy=0, rw=dst_w, rh=dst_h) */
	} else if (crop_fill == WMSSTV_IMG_FIT_CROP) {
		if (lhs > rhs) {
			sw = (int32_t)(((uint64_t)src_h * (uint64_t)dst_w) / (uint64_t)dst_h);
			if (sw < 1) sw = 1;
			sx0 = ((int32_t)src_w - sw) / 2;
		} else if (lhs < rhs) {
			sh = (int32_t)(((uint64_t)src_w * (uint64_t)dst_h) / (uint64_t)dst_w);
			if (sh < 1) sh = 1;
			sy0 = ((int32_t)src_h - sh) / 2;
		}
	} else {
		if (lhs > rhs) {
			rh = (uint32_t)(((uint64_t)dst_w * (uint64_t)src_h) / (uint64_t)src_w);
			if (rh < 1U) rh = 1U;
			oy = ((uint32_t)dst_h - rh) / 2U;
		} else if (lhs < rhs) {
			rw = (uint32_t)(((uint64_t)dst_h * (uint64_t)src_w) / (uint64_t)src_h);
			if (rw < 1U) rw = 1U;
			ox = ((uint32_t)dst_w - rw) / 2U;
		}
	}

	for (dy = 0U; dy < rh; ++dy) {
		uint32_t fy_q8 = (rh > 1U) ? (uint32_t)(((uint64_t)dy * (uint64_t)(sh - 1) * 256U) / (uint64_t)(rh - 1U)) : 0U;
		uint32_t y0 = (uint32_t)sy0 + (fy_q8 >> 8);
		uint32_t y1 = (y0 + 1U < (uint32_t)src_h) ? (y0 + 1U) : y0;
		uint32_t wy1 = fy_q8 & 255U, wy0 = 256U - wy1;
		const uint8_t *row0 = src_rgb + (size_t)y0 * (size_t)src_w * 3U;
		const uint8_t *row1 = src_rgb + (size_t)y1 * (size_t)src_w * 3U;
		uint8_t *dst_row = dst_rgb + ((size_t)(oy + dy) * (size_t)dst_w + (size_t)ox) * 3U;

		for (dx = 0U; dx < rw; ++dx) {
			uint32_t fx_q8 = (rw > 1U) ? (uint32_t)(((uint64_t)dx * (uint64_t)(sw - 1) * 256U) / (uint64_t)(rw - 1U)) : 0U;
			uint32_t x0 = (uint32_t)sx0 + (fx_q8 >> 8);
			uint32_t x1 = (x0 + 1U < (uint32_t)src_w) ? (x0 + 1U) : x0;
			uint32_t wx1 = fx_q8 & 255U, wx0 = 256U - wx1;
			uint32_t c;
			for (c = 0U; c < 3U; ++c) {
				uint32_t top = (uint32_t)row0[x0 * 3U + c] * wx0 + (uint32_t)row0[x1 * 3U + c] * wx1;
				uint32_t bot = (uint32_t)row1[x0 * 3U + c] * wx0 + (uint32_t)row1[x1 * 3U + c] * wx1;
				dst_row[dx * 3U + c] = (uint8_t)((top * wy0 + bot * wy1 + 32768U) >> 16);
			}
		}
	}
}

extern "C" int wmsstv_img_load_and_fit_w(
	const wchar_t *file_path, uint8_t *dst_rgb, uint16_t dst_w, uint16_t dst_h, int crop_fill)
{
	HANDLE hFile;
	DWORD file_size, bytes_read = 0;
	uint8_t *file_buf;
	unsigned char *decoded;
	int src_w = 0, src_h = 0, comp = 0;

	if (!file_path || !dst_rgb || dst_w == 0 || dst_h == 0) {
		return 0;
	}
	hFile = CreateFileW(file_path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile == INVALID_HANDLE_VALUE) {
		return 0;
	}
	file_size = GetFileSize(hFile, NULL);
	if (file_size == INVALID_FILE_SIZE || file_size == 0 || file_size > 16U * 1024U * 1024U) {
		CloseHandle(hFile);
		return 0;
	}
	file_buf = (uint8_t *)wmsstv_large_alloc((size_t)file_size);
	if (file_buf == NULL) {
		CloseHandle(hFile);
		return 0;
	}
	if (!ReadFile(hFile, file_buf, file_size, &bytes_read, NULL) || bytes_read != file_size) {
		wmsstv_large_free(file_buf);
		CloseHandle(hFile);
		return 0;
	}
	CloseHandle(hFile);

	decoded = stbi_load_from_memory(file_buf, (int)file_size, &src_w, &src_h, &comp, 3);
	wmsstv_large_free(file_buf);
	if (decoded == NULL || src_w <= 0 || src_h <= 0 || src_w > 8192 || src_h > 8192) {
		if (decoded != NULL) {
			stbi_image_free(decoded);
		}
		return 0;
	}

	wmsstv_img_scale_fit(decoded, (uint16_t)src_w, (uint16_t)src_h, dst_rgb, dst_w, dst_h, crop_fill);
	stbi_image_free(decoded);
	return 1;
}

struct png_write_ctx_t {
	HANDLE hFile;
	int    ok;
};

static void png_write_cb(void *context, void *data, int size)
{
	struct png_write_ctx_t *ctx = (struct png_write_ctx_t *)context;
	DWORD written = 0;
	if (!ctx || !ctx->ok || size <= 0) return;
	if (!WriteFile(ctx->hFile, data, (DWORD)size, &written, NULL) || (int)written != size) {
		ctx->ok = 0;
	}
}

static int has_min_free_space_w(const wchar_t *file_path, uint64_t min_bytes)
{
	wchar_t dir[MAX_PATH];
	wchar_t *slash;
	ULARGE_INTEGER avail, total, free_b;
	if (!file_path || !file_path[0]) return 1;
	wcsncpy(dir, file_path, MAX_PATH - 1);
	dir[MAX_PATH - 1] = L'\0';
	slash = wcsrchr(dir, L'\\');
	if (!slash) return 1;
	slash[1] = L'\0';
	avail.QuadPart = 0; total.QuadPart = 0; free_b.QuadPart = 0;
	if (!GetDiskFreeSpaceExW(dir, &avail, &total, &free_b)) {
		return 1; /* Unavailable on exotic FS -> allow CreateFileW to decide */
	}
	return ((uint64_t)avail.QuadPart >= min_bytes) ? 1 : 0;
}

extern "C" int wmsstv_img_save_png_w(
	const wchar_t *file_path, const uint8_t *rgb, uint16_t width, uint16_t height)
{
	struct png_write_ctx_t ctx;
	int res;

	if (!file_path || !rgb || width == 0 || height == 0) {
		return 0;
	}
	if (!has_min_free_space_w(file_path, 256U * 1024U)) {
		return 0;
	}
	ctx.hFile = CreateFileW(file_path, GENERIC_WRITE, 0, NULL,
		CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (ctx.hFile == INVALID_HANDLE_VALUE) {
		return 0;
	}
	ctx.ok = 1;
	res = stbi_write_png_to_func(png_write_cb, &ctx, (int)width, (int)height, 3, rgb, (int)width * 3);
	CloseHandle(ctx.hFile);
	if (res == 0 || !ctx.ok) {
		DeleteFileW(file_path);
		return 0;
	}
	return 1;
}

extern "C" int wmsstv_img_build_saved_path_w(
	wchar_t *out_path, size_t max_chars, const char *mode_short_name)
{
	wchar_t dir[MAX_PATH];
	wchar_t *slash;
	wchar_t mode_w[32];
	SYSTEMTIME st;
	size_t i;

	if (!out_path || max_chars < 64U) return 0;
	if (GetModuleFileNameW(NULL, dir, MAX_PATH - 32) == 0) return 0;
	slash = wcsrchr(dir, L'\\');
	if (slash == NULL) return 0;
	slash[1] = L'\0';
	wcscat(dir, L"SavedSSTV");
	CreateDirectoryW(dir, NULL);

	if (!mode_short_name || !mode_short_name[0]) mode_short_name = "sstv";
	for (i = 0; i < 31U && mode_short_name[i] != '\0'; ++i) {
		char c = mode_short_name[i];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
			mode_w[i] = (wchar_t)c;
		} else {
			mode_w[i] = L'_';
		}
	}
	mode_w[i] = L'\0';
	GetLocalTime(&st);
	_snwprintf(out_path, max_chars - 1U, L"%s\\SSTV_%04u%02u%02u_%02u%02u%02u_%s.png",
		dir, (unsigned)st.wYear, (unsigned)st.wMonth, (unsigned)st.wDay,
		(unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond, mode_w);
	out_path[max_chars - 1U] = L'\0';
	return 1;
}

extern "C" void wmsstv_img_generate_test_card(uint8_t *dst_rgb, uint16_t width, uint16_t height)
{
	static const uint8_t bars[8][3] = {
		{235,235,235}, {235,235,16}, {16,235,235}, {16,235,16},
		{235,16,235},  {235,16,16},  {16,16,235},  {24,24,24}
	};
	uint16_t x, y;
	uint16_t y_top = (uint16_t)(height / 7U);
	uint16_t y_mid = (uint16_t)((height * 2U) / 3U);
	uint16_t y_bot = (uint16_t)(height - height / 8U);

	if (!dst_rgb || width == 0 || height == 0) return;
	for (y = 0; y < height; ++y) {
		uint8_t *p = dst_rgb + (size_t)y * (size_t)width * 3U;
		for (x = 0; x < width; ++x) {
			uint8_t r = 18, g = 24, b = 42;
			if (y < y_top || y >= y_bot) {
				r = 14; g = 22; b = 44;
			} else if (y < y_mid) {
				uint32_t idx = ((uint32_t)x * 8U) / (uint32_t)width;
				if (idx > 7U) idx = 7U;
				r = bars[idx][0]; g = bars[idx][1]; b = bars[idx][2];
			} else {
				uint32_t step = ((uint32_t)x * 16U) / (uint32_t)width;
				uint8_t v = (uint8_t)((step * 255U) / 15U);
				r = v; g = v; b = v;
				if (((x * 16U) % width) < 2U && y > y_mid + 4U && y < y_mid + 14U) {
					r = 255; g = 200; b = 0;
				}
			}
			if (x == 0 || x == width - 1 || y == 0 || y == height - 1) {
				r = 255; g = 255; b = 255;
			}
			p[0] = r; p[1] = g; p[2] = b;
			p += 3;
		}
	}
}

static void put_px(uint8_t *rgb, uint16_t w, uint16_t h, int x, int y, uint8_t r, uint8_t g, uint8_t b)
{
	if (x >= 0 && y >= 0 && x < (int)w && y < (int)h) {
		uint8_t *p = rgb + ((size_t)y * (size_t)w + (size_t)x) * 3U;
		p[0] = r; p[1] = g; p[2] = b;
	}
}

static void draw_glyph(uint8_t *rgb, uint16_t w, uint16_t h, int gx, int gy, char ch, int scale,
	uint8_t r, uint8_t g, uint8_t b)
{
	int idx, row, col, sy, sx;
	if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
	if (ch < 32 || ch > 95) ch = '?';
	idx = (int)(ch - 32);
	for (row = 0; row < 8; ++row) {
		uint8_t bits = g_sstv_font8x8[idx][row];
		for (col = 0; col < 8; ++col) {
			if (bits & (0x80U >> col)) {
				for (sy = 0; sy < scale; ++sy) {
					for (sx = 0; sx < scale; ++sx) {
						put_px(rgb, w, h, gx + col * scale + sx, gy + row * scale + sy, r, g, b);
					}
				}
			}
		}
	}
}

extern "C" void wmsstv_img_draw_text(
	uint8_t *rgb, uint16_t width, uint16_t height, int x, int y,
	const char *text, int scale, uint8_t fg_r, uint8_t fg_g, uint8_t fg_b, int outline)
{
	int i, cx = x;
	if (!rgb || !text || scale < 1) return;
	for (i = 0; text[i] != '\0'; ++i) {
		if (outline) {
			draw_glyph(rgb, width, height, cx - 1, y,     text[i], scale, 0, 0, 0);
			draw_glyph(rgb, width, height, cx + 1, y,     text[i], scale, 0, 0, 0);
			draw_glyph(rgb, width, height, cx,     y - 1, text[i], scale, 0, 0, 0);
			draw_glyph(rgb, width, height, cx,     y + 1, text[i], scale, 0, 0, 0);
		}
		draw_glyph(rgb, width, height, cx, y, text[i], scale, fg_r, fg_g, fg_b);
		cx += 8 * scale;
	}
}

static void darken_band(uint8_t *rgb, uint16_t w, uint16_t h, int y0, int y1)
{
	int y, x;
	if (y0 < 0) y0 = 0;
	if (y1 > (int)h) y1 = (int)h;
	for (y = y0; y < y1; ++y) {
		uint8_t *p = rgb + (size_t)y * (size_t)w * 3U;
		for (x = 0; x < (int)w * 3; ++x) {
			p[x] = (uint8_t)(p[x] >> 1);
		}
	}
}

extern "C" void wmsstv_img_apply_overlay(
	uint8_t *rgb, uint16_t width, uint16_t height, const wmsstv_overlay_cfg_t *cfg)
{
	int scale_top, scale_bot, pad, tw;
	if (!rgb || !cfg || !cfg->enabled || width < 64 || height < 64) return;
	scale_top = (width >= 500) ? 4 : 2;
	scale_bot = (width >= 500) ? 2 : 1;
	pad = scale_top * 3;

	if (cfg->callsign[0] != '\0') {
		int bh = 8 * scale_top + pad * 2;
		if (cfg->draw_banner) darken_band(rgb, width, height, 0, bh);
		tw = (int)strlen(cfg->callsign) * 8 * scale_top;
		wmsstv_img_draw_text(rgb, width, height, ((int)width - tw) / 2, pad,
			cfg->callsign, scale_top, 255, 235, 64, 1);
	}
	if (cfg->subtitle[0] != '\0') {
		int bh = 8 * scale_bot + pad * 2;
		int y0 = (int)height - bh;
		if (cfg->draw_banner) darken_band(rgb, width, height, y0, (int)height);
		tw = (int)strlen(cfg->subtitle) * 8 * scale_bot;
		wmsstv_img_draw_text(rgb, width, height, ((int)width - tw) / 2, y0 + pad,
			cfg->subtitle, scale_bot, 235, 245, 255, 1);
	}
}
