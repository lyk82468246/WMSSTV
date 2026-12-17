/*
 * sstv_view.cpp -- High-DPI adaptive SSTV workspace view
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#include "sstv_view.h"
#include "file_picker.h"
#include "../common/i18n.h"
#include "../common/ini_config.h"
#include "../modems/sstv/sstv_modes.h"
#include "../modems/sstv/sstv_image.h"
#include "../platform/wm_shell_compat.h"

#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SSTV_VIEW_CLASS   L"WMSSTV_VIEW_CLASS"
#define IDC_SSTV_MODE     4101
#define IDC_SSTV_BTN_RX   4102
#define IDC_SSTV_BTN_TX   4103
#define IDC_SSTV_BTN_STOP 4104
#define IDC_SSTV_BTN_LOAD 4105
#define IDC_SSTV_BTN_SAVE 4106
#define IDT_SSTV_TOAST    4199

#define WF_DIB_W          WMSSTV_SPEC_BINS
#define WF_DIB_H          48

extern "C" int sstv_show_overlay_modal(HWND hParent, HINSTANCE hInst, wmsstv_overlay_cfg_t *cfg);

struct wmsstv_sstv_view_t {
	HWND                   hwnd;
	HWND                   hparent;
	HINSTANCE              hinst;
	HFONT                  hfont;
	int                    dpi;

	HWND                   h_combo;
	HWND                   h_rx;
	HWND                   h_tx;
	HWND                   h_stop;
	HWND                   h_load;
	HWND                   h_save;

	wmsstv_sstv_session_t *sess;
	int                    show_tx_preview;
	int                    is_smartphone;
	wmsstv_sstv_mode_id_t  selected_mode; /* WMSSTV_MODE_UNKNOWN = Auto VIS */

	HDC                    canvas_dc;
	HBITMAP                canvas_bmp;
	HBITMAP                canvas_old;
	uint8_t               *canvas_bits;
	uint16_t               frame_w;
	uint16_t               frame_h;

	HDC                    wf_dc;
	HBITMAP                wf_bmp;
	HBITMAP                wf_old;
	uint8_t               *wf_bits;

	HDC                    back_dc;
	HBITMAP                back_bmp;
	HBITMAP                back_old;
	int                    back_w;
	int                    back_h;
	int                    last_tx_pct;

	RECT                   rc_wf;
	RECT                   rc_canvas;
	RECT                   rc_status;
	wchar_t                toast_msg[96];
};

static int scale_dpi(int px, int dpi)
{
	return (px * dpi + 48) / 96;
}

static void wf_color_map(uint8_t v, uint8_t *r, uint8_t *g, uint8_t *b)
{
	if (v < 64) {
		*r = 0; *g = 0; *b = (uint8_t)(v * 3U);
	} else if (v < 128) {
		*r = 0; *g = (uint8_t)((v - 64) * 4U); *b = (uint8_t)(192 + (v - 64));
	} else if (v < 192) {
		*r = (uint8_t)((v - 128) * 4U); *g = 255; *b = (uint8_t)(255 - (v - 128) * 4U);
	} else {
		*r = 255; *g = (uint8_t)(255 - (v - 192) * 3U); *b = (uint8_t)((v - 192) * 4U);
	}
}

static int create_topdown_dib(HDC ref_dc, int w, int h, HDC *out_dc, HBITMAP *out_bmp, HBITMAP *out_old, uint8_t **out_bits)
{
	BITMAPINFO bmi;
	void *bits = NULL;
	HDC dc = CreateCompatibleDC(ref_dc);
	if (!dc) return 0;
	memset(&bmi, 0, sizeof(bmi));
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = w;
	bmi.bmiHeader.biHeight = -h; /* top-down */
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 24;
	bmi.bmiHeader.biCompression = BI_RGB;
	*out_bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
	if (!*out_bmp || !bits) {
		DeleteDC(dc);
		return 0;
	}
	*out_dc = dc;
	*out_old = (HBITMAP)SelectObject(dc, *out_bmp);
	*out_bits = (uint8_t *)bits;
	memset(bits, 0, (size_t)((((w * 3) + 3) & ~3) * h));
	return 1;
}

static void push_wf_row(wmsstv_sstv_view_t *v, const uint8_t bins[WMSSTV_SPEC_BINS])
{
	uint32_t stride = (((uint32_t)WF_DIB_W * 3U) + 3U) & ~3U;
	int y, x;
	if (!v || !v->wf_bits) return;
	for (y = WF_DIB_H - 1; y > 0; --y) {
		memcpy(v->wf_bits + (size_t)y * stride, v->wf_bits + (size_t)(y - 1) * stride, stride);
	}
	for (x = 0; x < WF_DIB_W; ++x) {
		uint8_t r, g, b;
		wf_color_map(bins[x], &r, &g, &b);
		v->wf_bits[x * 3 + 0] = b;
		v->wf_bits[x * 3 + 1] = g;
		v->wf_bits[x * 3 + 2] = r;
	}
}

static void refresh_canvas_from_session(wmsstv_sstv_view_t *v)
{
	uint16_t w = 0, h = 0;
	if (!v || !v->sess || !v->canvas_bits) return;
	if (wmsstv_sstv_session_copy_frame_bgr(v->sess, v->show_tx_preview,
		v->canvas_bits, WMSSTV_SSTV_MAX_WIDTH, WMSSTV_SSTV_MAX_HEIGHT, &w, &h)) {
		v->frame_w = w;
		v->frame_h = h;
	}
}

static void layout_controls(wmsstv_sstv_view_t *v)
{
	RECT rc;
	int w, h, wf_h, st_h, ctrl_h, pad, y_ctrl, btn_w, combo_w, x;
	if (!v || !v->hwnd) return;
	GetClientRect(v->hwnd, &rc);
	w = rc.right - rc.left;
	h = rc.bottom - rc.top;
	if (w < 60 || h < 80) return;

	pad = scale_dpi(3, v->dpi);
	ctrl_h = scale_dpi(22, v->dpi);

	if (w > (h * 115) / 100) {
		/* Landscape side-by-side (e.g. CE5 480x272, WM6 320x240 / 800x480) */
		int cw = (w * 60) / 100;
		int rx = cw + pad;
		int rw = w - rx - pad;
		int r_wf_h = h / 3;
		int l_ctrl_h = ctrl_h;
		int st_min = scale_dpi(18, v->dpi);
		int y = pad, bw3, bw2, max_ctrl;
		if (st_min > h / 8) st_min = h / 8;
		if (st_min < 16) st_min = 16;
		if (r_wf_h < scale_dpi(42, v->dpi)) r_wf_h = scale_dpi(42, v->dpi);
		if (r_wf_h > scale_dpi(84, v->dpi)) r_wf_h = scale_dpi(84, v->dpi);
		if (r_wf_h > (h * 30) / 100) r_wf_h = (h * 30) / 100;
		max_ctrl = (h - r_wf_h - st_min - pad * 6) / 3;
		if (max_ctrl < 20) max_ctrl = 20;
		if (l_ctrl_h > max_ctrl) l_ctrl_h = max_ctrl;

		v->rc_canvas.left = 0; v->rc_canvas.top = 0; v->rc_canvas.right = cw; v->rc_canvas.bottom = h;
		v->rc_wf.left = rx; v->rc_wf.top = y; v->rc_wf.right = w - pad; v->rc_wf.bottom = y + r_wf_h;
		y += r_wf_h + pad;

		MoveWindow(v->h_combo, rx, y, rw, scale_dpi(140, v->dpi), TRUE);
		y += l_ctrl_h + pad;

		bw3 = (rw - pad * 2) / 3;
		MoveWindow(v->h_rx,   rx,                 y, bw3, l_ctrl_h, TRUE);
		MoveWindow(v->h_tx,   rx + bw3 + pad,     y, bw3, l_ctrl_h, TRUE);
		MoveWindow(v->h_stop, rx + (bw3 + pad)*2, y, rw - (bw3 + pad)*2, l_ctrl_h, TRUE);
		y += l_ctrl_h + pad;

		bw2 = (rw - pad) / 2;
		MoveWindow(v->h_load, rx,           y, bw2, l_ctrl_h, TRUE);
		MoveWindow(v->h_save, rx + bw2 + pad, y, rw - bw2 - pad, l_ctrl_h, TRUE);
		y += l_ctrl_h + pad;

		v->rc_status.left = rx; v->rc_status.top = y;
		v->rc_status.right = w - pad; v->rc_status.bottom = h - pad;
		return;
	}

	wf_h = h / 6;
	if (wf_h < scale_dpi(36, v->dpi)) wf_h = scale_dpi(36, v->dpi);
	if (wf_h > scale_dpi(72, v->dpi)) wf_h = scale_dpi(72, v->dpi);
	if (wf_h > h / 4) wf_h = h / 4;
	st_h = scale_dpi(16, v->dpi);
	if (h < 280 && st_h > 17) st_h = 17;

	v->rc_wf.left = 0; v->rc_wf.top = 0; v->rc_wf.right = w; v->rc_wf.bottom = wf_h;

	if (w < scale_dpi(260, v->dpi)) {
		/* Compact 2-row control bar for 176x220 / 240x320 / 131-DPI WM5/WM6 Smartphone & QVGA */
		int row_h = ctrl_h;
		int y2, y1, avail = w - pad * 2, bw1, bw3;
		if (h < 280 && row_h > 22) row_h = 22;
		y2 = h - row_h - pad;
		y1 = y2 - row_h - pad;
		v->rc_status.left = pad; v->rc_status.top = y1 - st_h - pad;
		v->rc_status.right = w - pad; v->rc_status.bottom = y1 - pad;
		v->rc_canvas.left = 0; v->rc_canvas.top = wf_h;
		v->rc_canvas.right = w; v->rc_canvas.bottom = v->rc_status.top;

		combo_w = (avail * 48) / 100;
		bw1 = (avail - combo_w - pad * 2) / 2;
		x = pad;
		MoveWindow(v->h_combo, x, y1, combo_w, scale_dpi(140, v->dpi), TRUE); x += combo_w + pad;
		MoveWindow(v->h_rx,    x, y1, bw1, row_h, TRUE); x += bw1 + pad;
		MoveWindow(v->h_tx,    x, y1, w - x - pad, row_h, TRUE);

		bw3 = (avail - pad * 2) / 3;
		x = pad;
		MoveWindow(v->h_stop,  x, y2, bw3, row_h, TRUE); x += bw3 + pad;
		MoveWindow(v->h_load,  x, y2, bw3, row_h, TRUE); x += bw3 + pad;
		MoveWindow(v->h_save,  x, y2, w - x - pad, row_h, TRUE);
		return;
	}

	y_ctrl = h - ctrl_h - pad;
	v->rc_status.left = pad; v->rc_status.top = y_ctrl - st_h - pad;
	v->rc_status.right = w - pad; v->rc_status.bottom = y_ctrl - pad;
	v->rc_canvas.left = 0; v->rc_canvas.top = wf_h;
	v->rc_canvas.right = w; v->rc_canvas.bottom = v->rc_status.top;

	combo_w = (w * 34) / 100;
	if (combo_w < scale_dpi(74, v->dpi)) combo_w = scale_dpi(74, v->dpi);
	btn_w = (w - combo_w - pad * 7) / 5;
	if (btn_w < scale_dpi(28, v->dpi)) btn_w = scale_dpi(28, v->dpi);

	x = pad;
	MoveWindow(v->h_combo, x, y_ctrl, combo_w, scale_dpi(160, v->dpi), TRUE); x += combo_w + pad;
	MoveWindow(v->h_rx,    x, y_ctrl, btn_w, ctrl_h, TRUE); x += btn_w + pad;
	MoveWindow(v->h_tx,    x, y_ctrl, btn_w, ctrl_h, TRUE); x += btn_w + pad;
	MoveWindow(v->h_stop,  x, y_ctrl, btn_w, ctrl_h, TRUE); x += btn_w + pad;
	MoveWindow(v->h_load,  x, y_ctrl, btn_w, ctrl_h, TRUE); x += btn_w + pad;
	MoveWindow(v->h_save,  x, y_ctrl, w - x - pad, ctrl_h, TRUE);
}

static void draw_marker_line(HDC dc, const RECT *wf, int freq_hz, COLORREF col, const wchar_t *label)
{
	int x = wf->left + ((freq_hz - WMSSTV_SPEC_FREQ_MIN) * (wf->right - wf->left)) /
		(WMSSTV_SPEC_FREQ_MAX - WMSSTV_SPEC_FREQ_MIN);
	HPEN pen = CreatePen(PS_SOLID, 1, col);
	HPEN oldp = (HPEN)SelectObject(dc, pen);
	MoveToEx(dc, x, wf->top, NULL);
	LineTo(dc, x, wf->bottom);
	SelectObject(dc, oldp);
	DeleteObject(pen);
	SetTextColor(dc, col);
	ExtTextOutW(dc, x + 2, wf->top + 1, 0, NULL, label, (UINT)wcslen(label), NULL);
}

static HDC ensure_back_buffer(wmsstv_sstv_view_t *v, HDC ref_dc, int w, int h)
{
	HBITMAP bmp;
	HDC bdc;
	if (w <= 0 || h <= 0) return NULL;
	if (v->back_dc && v->back_w == w && v->back_h == h) return v->back_dc;
	if (v->back_dc) {
		SelectObject(v->back_dc, v->back_old);
		DeleteObject(v->back_bmp);
		DeleteDC(v->back_dc);
		v->back_dc = NULL; v->back_bmp = NULL; v->back_old = NULL;
		v->back_w = 0; v->back_h = 0;
	}
	bdc = CreateCompatibleDC(ref_dc);
	if (!bdc) return NULL;
	bmp = CreateCompatibleBitmap(ref_dc, w, h);
	if (!bmp) { DeleteDC(bdc); return NULL; }
	v->back_dc  = bdc;
	v->back_bmp = bmp;
	v->back_old = (HBITMAP)SelectObject(bdc, bmp);
	v->back_w   = w;
	v->back_h   = h;
	return bdc;
}

static void paint_view(wmsstv_sstv_view_t *v, HDC screen_dc, const RECT *rc_paint)
{
	wmsstv_session_snapshot_t sn;
	RECT rc_client, pr, tmp, wf_plot, meter_rc;
	HDC dc, bdc;
	HBRUSH bg_br;
	HFONT oldf = NULL;
	int meter_w = scale_dpi(10, v->dpi);
	int use_bb = 0;

	GetClientRect(v->hwnd, &rc_client);
	if (rc_client.right <= 0 || rc_client.bottom <= 0) return;
	if (rc_paint && rc_paint->right > rc_paint->left && rc_paint->bottom > rc_paint->top) {
		if (!IntersectRect(&pr, &rc_client, rc_paint)) return;
	} else {
		pr = rc_client;
	}

	bdc = ensure_back_buffer(v, screen_dc, rc_client.right, rc_client.bottom);
	if (bdc) { dc = bdc; use_bb = 1; } else { dc = screen_dc; }

	bg_br = CreateSolidBrush(RGB(18, 22, 30));
	FillRect(dc, &pr, bg_br);
	wmsstv_sstv_session_get_snapshot(v->sess, &sn);
	if (v->hfont) oldf = (HFONT)SelectObject(dc, v->hfont);
	SetBkMode(dc, TRANSPARENT);

	/* 1. Waterfall + frequency ruler + right-side peak/clip meter (only if dirty) */
	if (IntersectRect(&tmp, &pr, &v->rc_wf)) {
		wf_plot = v->rc_wf;
		wf_plot.right -= (meter_w + 2);
		if (wf_plot.right > wf_plot.left && v->wf_dc) {
			int ruler_h = scale_dpi(13, v->dpi);
			RECT r_top = wf_plot; r_top.bottom = wf_plot.top + ruler_h;
			HBRUSH rbr = CreateSolidBrush(RGB(10, 14, 22));
			FillRect(dc, &r_top, rbr);
			DeleteObject(rbr);
			StretchBlt(dc, wf_plot.left, wf_plot.top + ruler_h,
				wf_plot.right - wf_plot.left, wf_plot.bottom - wf_plot.top - ruler_h,
				v->wf_dc, 0, 0, WF_DIB_W, WF_DIB_H, SRCCOPY);
			draw_marker_line(dc, &wf_plot, 1200, RGB(255, 220, 40), L"1.2");
			draw_marker_line(dc, &wf_plot, 1500, RGB(80, 230, 255), L"1.5");
			draw_marker_line(dc, &wf_plot, 1900, RGB(90, 255, 110), L"1.9");
			draw_marker_line(dc, &wf_plot, 2300, RGB(255, 95, 95),  L"2.3");
			if (sn.current_freq_hz >= WMSSTV_SPEC_FREQ_MIN && sn.current_freq_hz <= WMSSTV_SPEC_FREQ_MAX) {
				int fx = wf_plot.left + ((sn.current_freq_hz - WMSSTV_SPEC_FREQ_MIN) * (wf_plot.right - wf_plot.left)) /
					(WMSSTV_SPEC_FREQ_MAX - WMSSTV_SPEC_FREQ_MIN);
				RECT dot = { fx - 2, wf_plot.top + ruler_h - 3, fx + 3, wf_plot.top + ruler_h + 2 };
				HBRUSH dbr = CreateSolidBrush(RGB(255, 255, 255));
				FillRect(dc, &dot, dbr);
				DeleteObject(dbr);
			}
		}
		meter_rc.left = wf_plot.right + 1; meter_rc.right = v->rc_wf.right - 1;
		meter_rc.top = v->rc_wf.top + 1; meter_rc.bottom = v->rc_wf.bottom - 1;
		if (meter_rc.bottom > meter_rc.top) {
			int mh = meter_rc.bottom - meter_rc.top;
			int fill_h = (int)(((int32_t)sn.peak_level * mh) / 32767);
			RECT mfill = meter_rc;
			HBRUSH mbr = CreateSolidBrush(sn.clipped ? RGB(255, 40, 40) : RGB(40, 220, 90));
			mfill.top = meter_rc.bottom - fill_h;
			FillRect(dc, &mfill, mbr);
			DeleteObject(mbr);
		}
	}

	/* 2. Center SSTV 24-bit DIB Canvas (aspect-preserving, only if dirty) */
	if (IntersectRect(&tmp, &pr, &v->rc_canvas) &&
		v->canvas_dc && v->frame_w > 0 && v->frame_h > 0 &&
		v->rc_canvas.right > v->rc_canvas.left && v->rc_canvas.bottom > v->rc_canvas.top) {
		int cw = v->rc_canvas.right - v->rc_canvas.left - 4;
		int ch = v->rc_canvas.bottom - v->rc_canvas.top - 4;
		int dw = cw, dh = ch, dx, dy;
		if ((int64_t)cw * (int64_t)v->frame_h > (int64_t)ch * (int64_t)v->frame_w) {
			dw = (ch * (int)v->frame_w) / (int)v->frame_h;
		} else {
			dh = (cw * (int)v->frame_h) / (int)v->frame_w;
		}
		dx = v->rc_canvas.left + (v->rc_canvas.right - v->rc_canvas.left - dw) / 2;
		dy = v->rc_canvas.top + (v->rc_canvas.bottom - v->rc_canvas.top - dh) / 2;
		StretchBlt(dc, dx, dy, dw, dh, v->canvas_dc, 0, 0, v->frame_w, v->frame_h, SRCCOPY);
		if (sn.state == WMSSTV_SESS_TX && dh > 4) {
			int py = dy + (dh * (int)sn.tx_progress_pct) / 100;
			HPEN p = CreatePen(PS_SOLID, 2, RGB(255, 60, 60));
			HPEN op = (HPEN)SelectObject(dc, p);
			MoveToEx(dc, dx, py, NULL); LineTo(dc, dx + dw, py);
			SelectObject(dc, op); DeleteObject(p);
		}
	}

	/* 3. Compact Status Bar (only if dirty) */
	if (IntersectRect(&tmp, &pr, &v->rc_status)) {
		wchar_t line[160];
		const wmsstv_sstv_mode_spec_t *sp = wmsstv_sstv_get_mode_spec(sn.active_mode);
		wchar_t mname[24];
		size_t mi;
		const char *mn = sp ? sp->name : NULL;
		if (mn) {
			for (mi = 0; mi < 23 && mn[mi]; ++mi) mname[mi] = (wchar_t)mn[mi];
			mname[mi] = L'\0';
		} else {
			wcsncpy(mname, wmsstv_tr(STR_MODE_AUTO_SHORT), 23); mname[23] = L'\0';
		}
		if (v->toast_msg[0] != L'\0') {
			wcsncpy(line, v->toast_msg, 159); line[159] = L'\0';
		} else if (sn.state == WMSSTV_SESS_TX) {
			_snwprintf(line, 159, wmsstv_tr(STR_ST_TX), mname, (unsigned)sn.tx_progress_pct, (long)sn.manual_slant_ppm);
		} else if (sn.state == WMSSTV_SESS_RX) {
			_snwprintf(line, 159, wmsstv_tr(STR_ST_RX),
				sn.sync_locked ? wmsstv_tr(STR_ST_RX_SYNC) : wmsstv_tr(STR_ST_RX_WAIT), mname,
				(unsigned)sn.rx_lines, (unsigned)sn.rx_height,
				(long)sn.current_freq_hz, (long)(sn.auto_slant ? sn.estimated_slant_ppm : sn.manual_slant_ppm),
				sn.clipped ? L" CLIP!" : (sn.rx_overruns ? L" OVR" : L""));
		} else {
			_snwprintf(line, 159, wmsstv_tr(STR_ST_IDLE), mname, (unsigned)v->frame_w, (unsigned)v->frame_h,
				v->show_tx_preview ? wmsstv_tr(STR_ST_TX_PREVIEW) : wmsstv_tr(STR_ST_RX_IMAGE));
		}
		line[159] = L'\0';
		SetTextColor(dc, RGB(220, 232, 245));
		DrawTextW(dc, line, -1, &v->rc_status,
			((v->rc_status.bottom - v->rc_status.top) > scale_dpi(26, v->dpi))
				? (DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX)
				: (DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX));
	}
	if (oldf) SelectObject(dc, oldf);
	DeleteObject(bg_br);

	/* Atomic single-shot blit of dirty region only -> zero flicker */
	if (use_bb) {
		BitBlt(screen_dc, pr.left, pr.top, pr.right - pr.left, pr.bottom - pr.top,
			dc, pr.left, pr.top, SRCCOPY);
	}
}

static void build_filter_w(wchar_t *dst, size_t cap, const wchar_t *lbl1, const wchar_t *pat1, const wchar_t *lbl2)
{
	size_t n = 0, len;
	const wchar_t *parts[4];
	int i;
	parts[0] = lbl1; parts[1] = pat1; parts[2] = lbl2; parts[3] = L"*.*";
	for (i = 0; i < 4; ++i) {
		len = wcslen(parts[i]);
		if (n + len + 2U >= cap) break;
		memcpy(dst + n, parts[i], (len + 1U) * sizeof(wchar_t));
		n += len + 1U;
	}
	dst[n] = L'\0';
}

static int pick_open_file_w(wmsstv_sstv_view_t *v, const wchar_t *filter, const wchar_t *exts, const wchar_t *title, wchar_t *out_path, DWORD max_chars)
{
	OPENFILENAMEW ofn;
	if (!v || !out_path || max_chars < 4) return 0;
	out_path[0] = L'\0';
#ifdef _WIN32_WCE
	/* WM5/WM6 Standard (Smartphone) and stripped CE5 lack \Windows\commdlg.dll;
	 * use our built-in D-Pad/touch file browser directly. */
	if (v->is_smartphone || GetFileAttributesW(L"\\Windows\\commdlg.dll") == 0xFFFFFFFFUL) {
		return wmsstv_pick_file_builtin_w(v->hwnd, v->hinst, title, exts, out_path, max_chars);
	}
#else
	(void)exts;
#endif
	memset(&ofn, 0, sizeof(ofn));
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = v->hwnd;
	ofn.lpstrFilter = filter;
	ofn.lpstrFile = out_path;
	ofn.nMaxFile = max_chars;
	ofn.lpstrTitle = title;
	ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
	return GetOpenFileNameW(&ofn) ? 1 : 0;
}

static void set_toast(wmsstv_sstv_view_t *v, const wchar_t *msg)
{
	wcsncpy(v->toast_msg, msg ? msg : L"", 95);
	v->toast_msg[95] = L'\0';
	if (v->hwnd) {
		if (v->toast_msg[0] != L'\0') SetTimer(v->hwnd, IDT_SSTV_TOAST, 1800, NULL);
		else KillTimer(v->hwnd, IDT_SSTV_TOAST);
		InvalidateRect(v->hwnd, &v->rc_status, FALSE);
	}
}

static void save_view_to_ini(wmsstv_sstv_view_t *v)
{
	wmsstv_app_config_t cfg;
	wmsstv_session_snapshot_t sn;
	wmsstv_overlay_cfg_t ocfg;
	if (!v || !v->sess) return;
	wmsstv_config_load_w(&cfg, NULL);
	wmsstv_sstv_session_get_snapshot(v->sess, &sn);
	wmsstv_sstv_session_get_overlay(v->sess, &ocfg);
	cfg.keep_backlight = sn.keep_backlight;
	cfg.auto_save_rx = sn.auto_save_png;
	cfg.default_mode = (int)v->selected_mode;
	cfg.manual_slant_ppm = sn.manual_slant_ppm;
	cfg.manual_freq_offset_hz = sn.manual_freq_offset_hz;
	strncpy(cfg.callsign, ocfg.callsign, WMSSTV_INI_TEXT_MAX - 1);
	cfg.callsign[WMSSTV_INI_TEXT_MAX - 1] = '\0';
	strncpy(cfg.subtitle, ocfg.subtitle, WMSSTV_INI_TEXT_MAX - 1);
	cfg.subtitle[WMSSTV_INI_TEXT_MAX - 1] = '\0';
	cfg.overlay_enabled = ocfg.enabled;
	cfg.image_fit_mode = sn.image_fit_mode;
	wmsstv_config_save_w(&cfg, NULL);
}

static wmsstv_sstv_mode_id_t active_tx_mode(const wmsstv_sstv_view_t *v)
{
	return (v->selected_mode == WMSSTV_MODE_UNKNOWN) ? WMSSTV_MODE_MARTIN_M1 : v->selected_mode;
}

extern "C" int sstv_view_handle_command(wmsstv_sstv_view_t *v, int cmd_id)
{
	wchar_t path[MAX_PATH];
	wmsstv_session_snapshot_t sn;
	if (!v || !v->sess) return 0;

	v->toast_msg[0] = L'\0';
	switch (cmd_id) {
	case ID_SSTV_START_RX:
		v->show_tx_preview = 0;
		wmsstv_sstv_session_set_forced_mode(v->sess, v->selected_mode);
		if (!wmsstv_sstv_session_start_rx(v->sess)) {
			set_toast(v, wmsstv_tr(STR_TOAST_RX_FAIL));
		}
		InvalidateRect(v->hwnd, NULL, FALSE);
		return 1;
	case ID_SSTV_START_TX:
		v->show_tx_preview = 1;
		if (!wmsstv_sstv_session_start_tx(v->sess, active_tx_mode(v))) {
			set_toast(v, wmsstv_tr(STR_TOAST_TX_FAIL));
		} else {
			refresh_canvas_from_session(v);
		}
		InvalidateRect(v->hwnd, NULL, FALSE);
		return 1;
	case ID_SSTV_STOP:
		wmsstv_sstv_session_stop(v->sess);
		InvalidateRect(v->hwnd, NULL, FALSE);
		return 1;
	case ID_SSTV_RESYNC:
		wmsstv_sstv_session_resync_rx(v->sess);
		set_toast(v, wmsstv_tr(STR_TOAST_RESYNC));
		return 1;
	case ID_SSTV_LOAD_IMAGE: {
		wchar_t flt[192];
		build_filter_w(flt, 192, wmsstv_tr(STR_FILTER_IMAGES), L"*.jpg;*.jpeg;*.png;*.bmp", wmsstv_tr(STR_FILTER_ALL));
		if (pick_open_file_w(v, flt, L"jpg;jpeg;png;bmp", wmsstv_tr(STR_DLG_PICK_IMG), path, MAX_PATH)) {
			if (wmsstv_sstv_session_load_tx_image_w(v->sess, path, active_tx_mode(v))) {
				v->show_tx_preview = 1;
				refresh_canvas_from_session(v);
				set_toast(v, wmsstv_tr(STR_TOAST_IMG_OK));
			} else {
				set_toast(v, wmsstv_tr(STR_TOAST_IMG_FAIL));
			}
			InvalidateRect(v->hwnd, NULL, FALSE);
		}
		return 1;
	}
	case ID_SSTV_LOAD_TESTCARD:
		wmsstv_sstv_session_prepare_test_card(v->sess, active_tx_mode(v));
		v->show_tx_preview = 1;
		refresh_canvas_from_session(v);
		set_toast(v, wmsstv_tr(STR_TOAST_TESTCARD));
		InvalidateRect(v->hwnd, NULL, FALSE);
		return 1;
	case ID_SSTV_SAVE_PNG:
		if (wmsstv_sstv_session_save_rx_png_w(v->sess, NULL)) {
			set_toast(v, wmsstv_tr(STR_TOAST_SAVE_OK));
		} else {
			set_toast(v, wmsstv_tr(STR_TOAST_SAVE_NONE));
		}
		return 1;
	case ID_SSTV_DECODE_WAV: {
		wchar_t flt[192];
		build_filter_w(flt, 192, wmsstv_tr(STR_FILTER_WAV), L"*.wav", wmsstv_tr(STR_FILTER_ALL));
		if (pick_open_file_w(v, flt, L"wav", wmsstv_tr(STR_DLG_PICK_WAV), path, MAX_PATH)) {
			v->show_tx_preview = 0;
			wmsstv_sstv_session_set_forced_mode(v->sess, v->selected_mode);
			if (wmsstv_sstv_session_decode_wav_w(v->sess, path)) {
				refresh_canvas_from_session(v);
				set_toast(v, wmsstv_tr(STR_TOAST_WAV_OK));
			} else {
				set_toast(v, wmsstv_tr(STR_TOAST_WAV_FAIL));
			}
			InvalidateRect(v->hwnd, NULL, FALSE);
		}
		return 1;
	}
	case ID_SSTV_OVERLAY_DLG: {
		wmsstv_overlay_cfg_t ocfg;
		wmsstv_sstv_session_get_overlay(v->sess, &ocfg);
		if (sstv_show_overlay_modal(v->hwnd, v->hinst, &ocfg)) {
			wmsstv_sstv_session_set_overlay(v->sess, &ocfg);
			wmsstv_sstv_session_rebuild_tx_preview(v->sess, active_tx_mode(v));
			save_view_to_ini(v);
			v->show_tx_preview = 1;
			refresh_canvas_from_session(v);
			InvalidateRect(v->hwnd, NULL, FALSE);
		}
		return 1;
	}
	case ID_SSTV_FIT_LETTERBOX:
	case ID_SSTV_FIT_CROP:
	case ID_SSTV_FIT_STRETCH: {
		int fm = (cmd_id == ID_SSTV_FIT_LETTERBOX) ? WMSSTV_IMG_FIT_LETTERBOX
		       : (cmd_id == ID_SSTV_FIT_STRETCH)   ? WMSSTV_IMG_FIT_STRETCH
		                                           : WMSSTV_IMG_FIT_CROP;
		wmsstv_sstv_session_set_image_fit(v->sess, fm);
		wmsstv_sstv_session_rebuild_tx_preview(v->sess, active_tx_mode(v));
		save_view_to_ini(v);
		v->show_tx_preview = 1;
		refresh_canvas_from_session(v);
		{
			wchar_t tbuf[96];
			_snwprintf(tbuf, 95, L"%s: %s", wmsstv_tr(STR_MENU_IMG_FIT),
				wmsstv_tr((fm == WMSSTV_IMG_FIT_LETTERBOX) ? STR_IMG_FIT_LETTERBOX
					: (fm == WMSSTV_IMG_FIT_STRETCH) ? STR_IMG_FIT_STRETCH : STR_IMG_FIT_CROP));
			tbuf[95] = L'\0';
			set_toast(v, tbuf);
		}
		InvalidateRect(v->hwnd, &v->rc_canvas, FALSE);
		return 1;
	}
	case ID_SSTV_SLANT_AUTO:
	case ID_SSTV_SLANT_MINUS:
	case ID_SSTV_SLANT_PLUS:
	case ID_SSTV_SLANT_ZERO:
		wmsstv_sstv_session_get_snapshot(v->sess, &sn);
		if (cmd_id == ID_SSTV_SLANT_AUTO) sn.auto_slant = !sn.auto_slant;
		else if (cmd_id == ID_SSTV_SLANT_MINUS) sn.manual_slant_ppm -= 500;
		else if (cmd_id == ID_SSTV_SLANT_PLUS)  sn.manual_slant_ppm += 500;
		else sn.manual_slant_ppm = 0;
		wmsstv_sstv_session_set_adjustments(v->sess, sn.manual_freq_offset_hz, sn.manual_slant_ppm, sn.auto_slant);
		save_view_to_ini(v);
		InvalidateRect(v->hwnd, &v->rc_status, FALSE);
		return 1;
	case ID_SSTV_OPT_AUTOSAVE:
	case ID_SSTV_OPT_BACKLIGHT:
		wmsstv_sstv_session_get_snapshot(v->sess, &sn);
		if (cmd_id == ID_SSTV_OPT_AUTOSAVE) sn.auto_save_png = !sn.auto_save_png;
		else sn.keep_backlight = !sn.keep_backlight;
		wmsstv_sstv_session_set_options(v->sess, sn.auto_save_png, sn.keep_backlight);
		save_view_to_ini(v);
		return 1;
	default:
		return 0;
	}
}

static LRESULT CALLBACK SstvViewWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	wmsstv_sstv_view_t *v = (wmsstv_sstv_view_t *)GetWindowLong(hWnd, GWL_USERDATA);
	switch (msg) {
	case WM_ERASEBKGND:
		return 1;
	case WM_SIZE:
		if (v) layout_controls(v);
		return 0;
	case WM_TIMER:
		if (v && wParam == IDT_SSTV_TOAST) {
			KillTimer(hWnd, IDT_SSTV_TOAST);
			v->toast_msg[0] = L'\0';
			InvalidateRect(hWnd, &v->rc_status, FALSE);
			return 0;
		}
		break;
	case WM_LBUTTONDOWN:
		if (v && v->sess) {
			POINT pt;
			pt.x = (int)(short)LOWORD(lParam);
			pt.y = (int)(short)HIWORD(lParam);
			if (PtInRect(&v->rc_canvas, pt)) {
				/* Consume WM_LBUTTONDOWN directly so WM6.5 TouchGWES gesture engine
				 * cannot swallow WM_LBUTTONUP on 192-DPI resistive screens. */
				if (v->show_tx_preview) {
					wmsstv_session_snapshot_t sn;
					wmsstv_sstv_session_get_snapshot(v->sess, &sn);
					if (sn.state == WMSSTV_SESS_IDLE) {
						int next_cmd = (sn.image_fit_mode == WMSSTV_IMG_FIT_CROP) ? ID_SSTV_FIT_LETTERBOX
						             : (sn.image_fit_mode == WMSSTV_IMG_FIT_LETTERBOX) ? ID_SSTV_FIT_STRETCH
						                                                               : ID_SSTV_FIT_CROP;
						if (v->hparent) SendMessage(v->hparent, WM_COMMAND, (WPARAM)next_cmd, 0);
						else sstv_view_handle_command(v, next_cmd);
					}
				}
				return 0;
			}
		}
		break;
	case WM_PAINT: {
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(hWnd, &ps);
		if (v) paint_view(v, dc, &ps.rcPaint);
		EndPaint(hWnd, &ps);
		return 0;
	}
	case WM_APP_SSTV_SPECTRUM:
		if (v) {
			uint8_t bins[WMSSTV_SPEC_BINS];
			if (wmsstv_sstv_session_copy_spectrum(v->sess, bins)) {
				push_wf_row(v, bins);
				InvalidateRect(hWnd, &v->rc_wf, FALSE);
			}
		}
		return 0;
	case WM_APP_SSTV_SCANLINE:
		if (v && !v->show_tx_preview) {
			refresh_canvas_from_session(v);
			InvalidateRect(hWnd, &v->rc_canvas, FALSE);
		}
		return 0;
	case WM_APP_SSTV_STATUS:
		if (v) {
			wmsstv_session_snapshot_t sn;
			int need_canvas = 0;
			if (lParam == -100) {
				/* TX finished cleanly -> auto return to RX */
				v->show_tx_preview = 0;
				v->last_tx_pct = -1;
				wmsstv_sstv_session_start_rx(v->sess);
				need_canvas = 1;
			}
			wmsstv_sstv_session_get_snapshot(v->sess, &sn);
			if (sn.state == WMSSTV_SESS_TX) {
				if ((int)sn.tx_progress_pct != v->last_tx_pct) {
					v->last_tx_pct = (int)sn.tx_progress_pct;
					need_canvas = 1;
				}
			} else if (v->last_tx_pct >= 0) {
				v->last_tx_pct = -1;
				need_canvas = 1;
			}
			InvalidateRect(hWnd, &v->rc_status, FALSE);
			if (need_canvas) InvalidateRect(hWnd, &v->rc_canvas, FALSE);
		}
		return 0;
	case WM_COMMAND:
		if (v) {
			int id = LOWORD(wParam), code = HIWORD(wParam);
			if (id == IDC_SSTV_MODE && code == CBN_SELCHANGE) {
				int sel = (int)SendMessage(v->h_combo, CB_GETCURSEL, 0, 0);
				v->selected_mode = (sel <= 0) ? WMSSTV_MODE_UNKNOWN : (wmsstv_sstv_mode_id_t)(sel - 1);
				wmsstv_sstv_session_set_forced_mode(v->sess, v->selected_mode);
				save_view_to_ini(v);
				if (v->show_tx_preview) {
					wmsstv_sstv_session_rebuild_tx_preview(v->sess, active_tx_mode(v));
					refresh_canvas_from_session(v);
				}
				InvalidateRect(hWnd, NULL, FALSE);
				return 0;
			}
			if (id == IDC_SSTV_BTN_RX)   { sstv_view_handle_command(v, ID_SSTV_START_RX); return 0; }
			if (id == IDC_SSTV_BTN_TX)   { sstv_view_handle_command(v, ID_SSTV_START_TX); return 0; }
			if (id == IDC_SSTV_BTN_STOP) { sstv_view_handle_command(v, ID_SSTV_STOP); return 0; }
			if (id == IDC_SSTV_BTN_LOAD) { sstv_view_handle_command(v, ID_SSTV_LOAD_IMAGE); return 0; }
			if (id == IDC_SSTV_BTN_SAVE) { sstv_view_handle_command(v, ID_SSTV_SAVE_PNG); return 0; }
		}
		break;
	default:
		break;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

extern "C" int sstv_view_register_class(HINSTANCE hInst)
{
	WNDCLASSW wc;
	memset(&wc, 0, sizeof(wc));
	wc.style = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = SstvViewWndProc;
	wc.hInstance = hInst;
	wc.lpszClassName = SSTV_VIEW_CLASS;
	return RegisterClassW(&wc) ? 1 : 0;
}

extern "C" wmsstv_sstv_view_t *sstv_view_create(HWND hParent, HINSTANCE hInst, wmsstv_ptt_cb_t ptt_cb, void *ptt_ud)
{
	wmsstv_sstv_view_t *v = (wmsstv_sstv_view_t *)calloc(1, sizeof(wmsstv_sstv_view_t));
	HDC dc;
	LOGFONTW lf;
	int i;
	if (!v) return NULL;
	v->hparent = hParent;
	v->hinst = hInst;
	v->selected_mode = WMSSTV_MODE_UNKNOWN;
	v->show_tx_preview = 1;
	v->last_tx_pct = -1;

	dc = GetDC(hParent);
	v->dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
	if (v->dpi < 72) v->dpi = 96;
	create_topdown_dib(dc, WMSSTV_SSTV_MAX_WIDTH, WMSSTV_SSTV_MAX_HEIGHT,
		&v->canvas_dc, &v->canvas_bmp, &v->canvas_old, &v->canvas_bits);
	create_topdown_dib(dc, WF_DIB_W, WF_DIB_H,
		&v->wf_dc, &v->wf_bmp, &v->wf_old, &v->wf_bits);
	if (dc) ReleaseDC(hParent, dc);

	memset(&lf, 0, sizeof(lf));
	{
		int fpx = scale_dpi(11, v->dpi);
		int scr_w = GetSystemMetrics(SM_CXSCREEN);
		if (scr_w > 0 && scr_w <= 240 && fpx > 12) fpx = 12;
		lf.lfHeight = -fpx;
	}
	lf.lfWeight = FW_NORMAL;
	lf.lfCharSet = DEFAULT_CHARSET;
	wcsncpy(lf.lfFaceName, L"Tahoma", LF_FACESIZE - 1);
	v->hfont = CreateFontIndirectW(&lf);

	v->hwnd = CreateWindowExW(0, SSTV_VIEW_CLASS, L"", WS_CHILD | WS_CLIPCHILDREN,
		0, 0, 240, 240, hParent, NULL, hInst, NULL);
	if (!v->hwnd) { sstv_view_destroy(v); return NULL; }
	SetWindowLong(v->hwnd, GWL_USERDATA, (LONG)v);

	v->h_combo = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
		0, 0, 80, 120, v->hwnd, (HMENU)IDC_SSTV_MODE, hInst, NULL);
	v->h_rx   = CreateWindowW(L"BUTTON", wmsstv_tr(STR_BTN_RX),   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 32, 20, v->hwnd, (HMENU)IDC_SSTV_BTN_RX, hInst, NULL);
	v->h_tx   = CreateWindowW(L"BUTTON", wmsstv_tr(STR_BTN_TX),   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 32, 20, v->hwnd, (HMENU)IDC_SSTV_BTN_TX, hInst, NULL);
	v->h_stop = CreateWindowW(L"BUTTON", wmsstv_tr(STR_BTN_STOP), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 32, 20, v->hwnd, (HMENU)IDC_SSTV_BTN_STOP, hInst, NULL);
	v->h_load = CreateWindowW(L"BUTTON", wmsstv_tr(STR_BTN_LOAD), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 32, 20, v->hwnd, (HMENU)IDC_SSTV_BTN_LOAD, hInst, NULL);
	v->h_save = CreateWindowW(L"BUTTON", wmsstv_tr(STR_BTN_SAVE), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 32, 20, v->hwnd, (HMENU)IDC_SSTV_BTN_SAVE, hInst, NULL);

	SendMessageW(v->h_combo, CB_ADDSTRING, 0, (LPARAM)wmsstv_tr(STR_MODE_AUTO_VIS));
	for (i = 0; i < WMSSTV_MODE_COUNT; ++i) {
		const wmsstv_sstv_mode_spec_t *sp = wmsstv_sstv_get_mode_spec((wmsstv_sstv_mode_id_t)i);
		wchar_t nm[32];
		size_t k;
		for (k = 0; k < 31 && sp && sp->name[k]; ++k) nm[k] = (wchar_t)sp->name[k];
		nm[k] = L'\0';
		SendMessageW(v->h_combo, CB_ADDSTRING, 0, (LPARAM)nm);
	}
	SendMessageW(v->h_combo, CB_SETCURSEL, 0, 0);
	if (v->hfont) {
		HWND ctrls[6] = { v->h_combo, v->h_rx, v->h_tx, v->h_stop, v->h_load, v->h_save };
		for (i = 0; i < 6; ++i) SendMessage(ctrls[i], WM_SETFONT, (WPARAM)v->hfont, FALSE);
	}

	v->sess = wmsstv_sstv_session_create(v->hwnd, ptt_cb, ptt_ud);
	if (v->sess) {
		wmsstv_app_config_t cfg;
		wmsstv_overlay_cfg_t ocfg;
		wmsstv_config_load_w(&cfg, NULL);
		wmsstv_sstv_session_set_options(v->sess, cfg.auto_save_rx, cfg.keep_backlight);
		wmsstv_sstv_session_set_image_fit(v->sess, cfg.image_fit_mode);
		wmsstv_sstv_session_set_adjustments(v->sess, cfg.manual_freq_offset_hz, cfg.manual_slant_ppm, 1);
		wmsstv_overlay_defaults(&ocfg);
		ocfg.enabled = cfg.overlay_enabled;
		strncpy(ocfg.callsign, cfg.callsign, WMSSTV_OVERLAY_MAX_TEXT - 1);
		strncpy(ocfg.subtitle, cfg.subtitle, WMSSTV_OVERLAY_MAX_TEXT - 1);
		wmsstv_sstv_session_set_overlay(v->sess, &ocfg);
		if (cfg.default_mode >= 0 && cfg.default_mode < WMSSTV_MODE_COUNT) {
			v->selected_mode = (wmsstv_sstv_mode_id_t)cfg.default_mode;
			SendMessageW(v->h_combo, CB_SETCURSEL, (WPARAM)(cfg.default_mode + 1), 0);
		}
		wmsstv_sstv_session_prepare_test_card(v->sess, active_tx_mode(v));
	}
	refresh_canvas_from_session(v);
	return v;
}

extern "C" int sstv_view_gui_capture_feed(wmsstv_sstv_view_t *v, const wchar_t *wav_path)
{
	int ok, r, b;
	uint8_t row[WMSSTV_SPEC_BINS];
	if (!v || !v->sess || !wav_path) return 0;
	v->show_tx_preview = 0;
	wmsstv_sstv_session_set_options(v->sess, 0, 0);
	wmsstv_sstv_session_set_forced_mode(v->sess, WMSSTV_MODE_UNKNOWN);
	ok = wmsstv_sstv_session_decode_wav_w(v->sess, wav_path);
	for (r = 0; r < WF_DIB_H; ++r) {
		for (b = 0; b < WMSSTV_SPEC_BINS; ++b) {
			int f = WMSSTV_SPEC_FREQ_MIN + (b * (WMSSTV_SPEC_FREQ_MAX - WMSSTV_SPEC_FREQ_MIN)) / (WMSSTV_SPEC_BINS - 1);
			int v0 = 28 + ((r * 7 + b * 3) & 31);
			if (abs(f - 1200) < 45) v0 = 220;
			else if (f >= 1500 && f <= 2300) v0 = 90 + ((r * 13 + b * 17) & 127);
			row[b] = (uint8_t)(v0 > 255 ? 255 : v0);
		}
		push_wf_row(v, row);
	}
	refresh_canvas_from_session(v);
	InvalidateRect(v->hwnd, NULL, FALSE);
	UpdateWindow(v->hwnd);
	return ok;
}

extern "C" void sstv_view_destroy(wmsstv_sstv_view_t *v)
{
	if (!v) return;
	if (v->sess) { wmsstv_sstv_session_destroy(v->sess); v->sess = NULL; }
	if (v->hwnd) { DestroyWindow(v->hwnd); v->hwnd = NULL; }
	if (v->canvas_dc) { SelectObject(v->canvas_dc, v->canvas_old); DeleteObject(v->canvas_bmp); DeleteDC(v->canvas_dc); }
	if (v->wf_dc) { SelectObject(v->wf_dc, v->wf_old); DeleteObject(v->wf_bmp); DeleteDC(v->wf_dc); }
	if (v->back_dc) { SelectObject(v->back_dc, v->back_old); DeleteObject(v->back_bmp); DeleteDC(v->back_dc); }
	if (v->hfont) DeleteObject(v->hfont);
	free(v);
}

extern "C" HWND sstv_view_hwnd(const wmsstv_sstv_view_t *v) { return v ? v->hwnd : NULL; }
extern "C" void sstv_view_show(wmsstv_sstv_view_t *v, int show)
{
	if (v && v->hwnd) ShowWindow(v->hwnd, show ? SW_SHOW : SW_HIDE);
}
extern "C" void sstv_view_resize(wmsstv_sstv_view_t *v, int x, int y, int w, int h)
{
	if (v && v->hwnd) { MoveWindow(v->hwnd, x, y, w, h, TRUE); layout_controls(v); }
}
extern "C" void sstv_view_stop_audio(wmsstv_sstv_view_t *v)
{
	if (v && v->sess) wmsstv_sstv_session_stop(v->sess);
}
extern "C" void sstv_view_sync_callsign_from_stninfo(wmsstv_sstv_view_t *v, const wchar_t *callsign_w)
{
	wmsstv_overlay_cfg_t ocfg;
	size_t i;
	if (!v || !v->sess || !callsign_w || !callsign_w[0]) return;
	wmsstv_sstv_session_get_overlay(v->sess, &ocfg);
	for (i = 0; i < WMSSTV_OVERLAY_MAX_TEXT - 1 && callsign_w[i]; ++i) {
		ocfg.callsign[i] = (callsign_w[i] < 128) ? (char)callsign_w[i] : '?';
	}
	ocfg.callsign[i] = '\0';
	wmsstv_sstv_session_set_overlay(v->sess, &ocfg);
	wmsstv_sstv_session_rebuild_tx_preview(v->sess, active_tx_mode(v));
	refresh_canvas_from_session(v);
}
extern "C" void sstv_view_update_menu_checks(const wmsstv_sstv_view_t *v, HMENU hMenu)
{
	wmsstv_session_snapshot_t sn;
	if (!v || !v->sess || !hMenu) return;
	wmsstv_sstv_session_get_snapshot(v->sess, &sn);
	CheckMenuItem(hMenu, ID_SSTV_SLANT_AUTO, MF_BYCOMMAND | (sn.auto_slant ? MF_CHECKED : MF_UNCHECKED));
	CheckMenuItem(hMenu, ID_SSTV_OPT_AUTOSAVE, MF_BYCOMMAND | (sn.auto_save_png ? MF_CHECKED : MF_UNCHECKED));
	CheckMenuItem(hMenu, ID_SSTV_OPT_BACKLIGHT, MF_BYCOMMAND | (sn.keep_backlight ? MF_CHECKED : MF_UNCHECKED));
	CheckMenuItem(hMenu, ID_SSTV_FIT_CROP, MF_BYCOMMAND | (sn.image_fit_mode == WMSSTV_IMG_FIT_CROP ? MF_CHECKED : MF_UNCHECKED));
	CheckMenuItem(hMenu, ID_SSTV_FIT_LETTERBOX, MF_BYCOMMAND | (sn.image_fit_mode == WMSSTV_IMG_FIT_LETTERBOX ? MF_CHECKED : MF_UNCHECKED));
	CheckMenuItem(hMenu, ID_SSTV_FIT_STRETCH, MF_BYCOMMAND | (sn.image_fit_mode == WMSSTV_IMG_FIT_STRETCH ? MF_CHECKED : MF_UNCHECKED));
}

extern "C" int sstv_view_capture_size_png_w(wmsstv_sstv_view_t *v, int w, int h, const wchar_t *out_png_path)
{
	RECT old_rc;
	HDC ref_dc, mdc = NULL;
	HBITMAP bmp = NULL, oldb = NULL;
	uint8_t *bits = NULL, *rgb;
	int stride, x, y, i, ok = 0;
	HWND ctrls[6];

	if (!v || !v->hwnd || !out_png_path || w < 120 || h < 120) return 0;
	GetWindowRect(v->hwnd, &old_rc);
	MoveWindow(v->hwnd, 0, 0, w, h, TRUE);
	layout_controls(v);

	ref_dc = GetDC(v->hwnd);
	if (create_topdown_dib(ref_dc, w, h, &mdc, &bmp, &oldb, &bits)) {
		paint_view(v, mdc, NULL);
		/* Overlay child button/combo chrome so offscreen capture matches live UI */
		ctrls[0] = v->h_combo; ctrls[1] = v->h_rx; ctrls[2] = v->h_tx;
		ctrls[3] = v->h_stop;  ctrls[4] = v->h_load; ctrls[5] = v->h_save;
		{
			HFONT oldf = v->hfont ? (HFONT)SelectObject(mdc, v->hfont) : NULL;
			HBRUSH bbr = CreateSolidBrush(RGB(224, 228, 236));
			HPEN pen = CreatePen(PS_SOLID, 1, RGB(90, 100, 118));
			HPEN oldp = (HPEN)SelectObject(mdc, pen);
			SetBkMode(mdc, TRANSPARENT);
			SetTextColor(mdc, RGB(20, 24, 32));
			for (i = 0; i < 6; ++i) {
				RECT cr;
				POINT pt;
				wchar_t txt[32];
				GetWindowRect(ctrls[i], &cr);
				pt.x = cr.left; pt.y = cr.top; ScreenToClient(v->hwnd, &pt);
				cr.right = pt.x + (cr.right - cr.left);
				cr.bottom = pt.y + (cr.bottom - cr.top);
				cr.left = pt.x; cr.top = pt.y;
				if (i == 0 && (cr.bottom - cr.top) > scale_dpi(28, v->dpi)) cr.bottom = cr.top + scale_dpi(22, v->dpi);
				FillRect(mdc, &cr, bbr);
				Rectangle(mdc, cr.left, cr.top, cr.right, cr.bottom);
				GetWindowTextW(ctrls[i], txt, 31); txt[31] = L'\0';
				if (i == 0 && txt[0] == L'\0') { wcsncpy(txt, wmsstv_tr(STR_MODE_AUTO_VIS), 31); txt[31] = L'\0'; }
				DrawTextW(mdc, txt, -1, &cr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			}
			SelectObject(mdc, oldp); DeleteObject(pen); DeleteObject(bbr);
			if (oldf) SelectObject(mdc, oldf);
		}

		stride = ((w * 3) + 3) & ~3;
		rgb = (uint8_t *)malloc((size_t)w * (size_t)h * 3U);
		if (rgb) {
			for (y = 0; y < h; ++y) {
				const uint8_t *sr = bits + (size_t)y * (size_t)stride;
				uint8_t *dr = rgb + (size_t)y * (size_t)w * 3U;
				for (x = 0; x < w; ++x) {
					dr[x * 3 + 0] = sr[x * 3 + 2];
					dr[x * 3 + 1] = sr[x * 3 + 1];
					dr[x * 3 + 2] = sr[x * 3 + 0];
				}
			}
			ok = wmsstv_img_save_png_w(out_png_path, rgb, (uint16_t)w, (uint16_t)h);
			free(rgb);
		}
		SelectObject(mdc, oldb); DeleteObject(bmp); DeleteDC(mdc);
	}
	if (ref_dc) ReleaseDC(v->hwnd, ref_dc);
	return ok;
}


static void set_btn_label(HWND hBtn, int is_sph, wchar_t key_ch, wmsstv_str_id_t sid)
{
	wchar_t buf[32];
	if (!hBtn) return;
	if (is_sph && key_ch) {
		_snwprintf(buf, 31, L"%c %s", key_ch, wmsstv_tr(sid));
		buf[31] = L'\0';
		SetWindowTextW(hBtn, buf);
	} else {
		SetWindowTextW(hBtn, wmsstv_tr(sid));
	}
}

extern "C" void sstv_view_retranslate(wmsstv_sstv_view_t *v)
{
	int cur_sel;
	if (!v) return;
	set_btn_label(v->h_rx,   v->is_smartphone, L'1', STR_BTN_RX);
	set_btn_label(v->h_tx,   v->is_smartphone, L'2', STR_BTN_TX);
	set_btn_label(v->h_stop, v->is_smartphone, L'3', STR_BTN_STOP);
	set_btn_label(v->h_load, v->is_smartphone, L'4', STR_BTN_LOAD);
	set_btn_label(v->h_save, v->is_smartphone, L'5', STR_BTN_SAVE);
	if (v->h_combo) {
		cur_sel = (int)SendMessageW(v->h_combo, CB_GETCURSEL, 0, 0);
		SendMessageW(v->h_combo, CB_DELETESTRING, 0, 0);
		SendMessageW(v->h_combo, CB_INSERTSTRING, 0, (LPARAM)wmsstv_tr(STR_MODE_AUTO_VIS));
		SendMessageW(v->h_combo, CB_SETCURSEL, (WPARAM)((cur_sel >= 0) ? cur_sel : 0), 0);
	}
	v->toast_msg[0] = L'\0';
	if (v->hwnd) InvalidateRect(v->hwnd, NULL, TRUE);
}

extern "C" void sstv_view_set_smartphone_mode(wmsstv_sstv_view_t *v, int is_smartphone)
{
	if (!v) return;
	v->is_smartphone = is_smartphone ? 1 : 0;
	sstv_view_retranslate(v);
}

extern "C" void sstv_view_on_wakeup(wmsstv_sstv_view_t *v)
{
	wmsstv_session_snapshot_t sn;
	if (!v || !v->sess) return;
	wmsstv_sstv_session_get_snapshot(v->sess, &sn);
	if (sn.state == WMSSTV_SESS_RX) {
		/* Reopen waveIn cleanly after WM suspend/resume or audio preemption. */
		wmsstv_sstv_session_stop(v->sess);
		wmsstv_sstv_session_start_rx(v->sess);
		if (v->hwnd) InvalidateRect(v->hwnd, NULL, FALSE);
	}
}

extern "C" void sstv_view_on_hibernate(wmsstv_sstv_view_t *v)
{
	wmsstv_session_snapshot_t sn;
	if (!v || !v->sess) return;
	wmsstv_sstv_session_get_snapshot(v->sess, &sn);
	if (sn.state == WMSSTV_SESS_IDLE) {
		wmsstv_sstv_session_stop(v->sess);
	}
}

extern "C" int sstv_view_pretranslate_msg(wmsstv_sstv_view_t *v, MSG *msg)
{
	HWND ctrls[6];
	int i, cur = -1;
	if (!v || !v->hwnd || !msg || !IsWindowVisible(v->hwnd)) return 0;

	ctrls[0] = v->h_combo; ctrls[1] = v->h_rx; ctrls[2] = v->h_tx;
	ctrls[3] = v->h_stop;  ctrls[4] = v->h_load; ctrls[5] = v->h_save;

	if (msg->message == WM_KEYDOWN) {
		WPARAM vk = msg->wParam;
		/* Smartphone one-handed numeric keypad shortcuts (accept both '0'..'7' and VK_NUMPAD0..7) */
		if (vk == '1' || vk == VK_NUMPAD1) { sstv_view_handle_command(v, ID_SSTV_START_RX); return 1; }
		if (vk == '2' || vk == VK_NUMPAD2) { sstv_view_handle_command(v, ID_SSTV_START_TX); return 1; }
		if (vk == '3' || vk == VK_NUMPAD3) { sstv_view_handle_command(v, ID_SSTV_STOP); return 1; }
		if (vk == '4' || vk == VK_NUMPAD4) { sstv_view_handle_command(v, ID_SSTV_LOAD_IMAGE); return 1; }
		if (vk == '5' || vk == VK_NUMPAD5) { sstv_view_handle_command(v, ID_SSTV_SAVE_PNG); return 1; }
		if (vk == '6' || vk == VK_NUMPAD6) { sstv_view_handle_command(v, ID_SSTV_LOAD_TESTCARD); return 1; }
		if (vk == '7' || vk == VK_NUMPAD7) { sstv_view_handle_command(v, ID_SSTV_OVERLAY_DLG); return 1; }
		if (vk == '0' || vk == VK_NUMPAD0) { sstv_view_handle_command(v, ID_SSTV_RESYNC); return 1; }

		for (i = 0; i < 6; ++i) {
			if (GetFocus() == ctrls[i]) { cur = i; break; }
		}
		if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN) {
			/* Let combo box use UP/DOWN when dropped down */
			if (cur == 0 && SendMessageW(v->h_combo, CB_GETDROPPEDSTATE, 0, 0) &&
			    (vk == VK_UP || vk == VK_DOWN)) {
				return 0;
			}
			if (cur < 0) cur = 0;
			else if (vk == VK_RIGHT || vk == VK_DOWN) cur = (cur + 1) % 6;
			else cur = (cur + 5) % 6;
			if (ctrls[cur]) SetFocus(ctrls[cur]);
			return 1;
		}
		if (vk == VK_RETURN && cur > 0 && ctrls[cur]) {
			SendMessageW(ctrls[cur], BM_CLICK, 0, 0);
			return 1;
		}
	}
	return IsDialogMessageW(v->hwnd, msg) ? 1 : 0;
}
