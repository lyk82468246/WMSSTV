/*
 * sstv_smoke.cpp -- Programmatic Callsign Overlay dialog & CLI headless smoke runner
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#include "sstv_view.h"
#include "../common/i18n.h"
#include "../common/version_info.h"
#include "../dsp_hal/cpu_probe.h"
#include "../platform/large_alloc.h"
#include "../platform/wm_shell_compat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OVERLAY_DLG_CLASS L"WMSSTV_OVERLAY_DLG"
#define IDC_OV_CALL       4201
#define IDC_OV_SUB        4202
#define IDC_OV_EN         4203
#define IDC_OV_BANNER     4204
#define IDC_OV_OK         IDOK
#define IDC_OV_CANCEL     IDCANCEL

struct overlay_dlg_state_t {
	wmsstv_overlay_cfg_t *cfg;
	HWND                  h_call;
	HWND                  h_sub;
	HWND                  h_en;
	HWND                  h_banner;
	int                   done;
	int                   accepted;
};

static LRESULT CALLBACK OverlayDlgProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	struct overlay_dlg_state_t *st = (struct overlay_dlg_state_t *)GetWindowLong(hWnd, GWL_USERDATA);
	switch (msg) {
	case WM_COMMAND:
		if (st && LOWORD(wParam) == IDC_OV_OK) {
			wchar_t buf[WMSSTV_OVERLAY_MAX_TEXT];
			size_t i;
			GetWindowTextW(st->h_call, buf, WMSSTV_OVERLAY_MAX_TEXT);
			for (i = 0; i < WMSSTV_OVERLAY_MAX_TEXT - 1 && buf[i]; ++i)
				st->cfg->callsign[i] = (buf[i] < 128) ? (char)buf[i] : '?';
			st->cfg->callsign[i] = '\0';
			GetWindowTextW(st->h_sub, buf, WMSSTV_OVERLAY_MAX_TEXT);
			for (i = 0; i < WMSSTV_OVERLAY_MAX_TEXT - 1 && buf[i]; ++i)
				st->cfg->subtitle[i] = (buf[i] < 128) ? (char)buf[i] : '?';
			st->cfg->subtitle[i] = '\0';
			st->cfg->enabled = (SendMessage(st->h_en, BM_GETCHECK, 0, 0) == BST_CHECKED) ? 1 : 0;
			st->cfg->draw_banner = (SendMessage(st->h_banner, BM_GETCHECK, 0, 0) == BST_CHECKED) ? 1 : 0;
			st->accepted = 1;
			st->done = 1;
			return 0;
		}
		if (st && LOWORD(wParam) == IDC_OV_CANCEL) {
			st->done = 1;
			return 0;
		}
		break;
	case WM_CLOSE:
		if (st) st->done = 1;
		return 0;
	default:
		break;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static int ov_sc(int px, int dpi) { return (px * dpi + 48) / 96; }

extern "C" int sstv_show_overlay_modal(HWND hParent, HINSTANCE hInst, wmsstv_overlay_cfg_t *cfg)
{
	WNDCLASSW wc;
	struct overlay_dlg_state_t st;
	HWND hDlg, ctrls[8];
	HDC dc;
	LOGFONTW lf;
	HFONT hfont;
	RECT prc;
	int dpi = 96, w, h, x = 8, y = 24, i;
	wchar_t wcall[WMSSTV_OVERLAY_MAX_TEXT], wsub[WMSSTV_OVERLAY_MAX_TEXT];
	size_t k;
	MSG msg;

	if (!cfg) return 0;
	dc = GetDC(hParent);
	if (dc) { dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(hParent, dc); }
	if (dpi < 72) dpi = 96;

	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = OverlayDlgProc;
	wc.hInstance = hInst;
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.lpszClassName = OVERLAY_DLG_CLASS;
	RegisterClassW(&wc);

	w = ov_sc(228, dpi); h = ov_sc(178, dpi);
	{
		int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
		if (sw > 40 && w > sw - 8) w = sw - 8;
		if (sh > 60 && h > sh - 32) h = sh - 32;
	}
	if (hParent && GetWindowRect(hParent, &prc)) {
		x = prc.left + ((prc.right - prc.left) - w) / 2;
		y = prc.top + ((prc.bottom - prc.top) - h) / 2;
		if (x < 0) x = ov_sc(4, dpi);
		if (y < 0) y = ov_sc(12, dpi);
	}
	memset(&st, 0, sizeof(st));
	st.cfg = cfg;

	hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, OVERLAY_DLG_CLASS, wmsstv_tr(STR_OV_TITLE),
		WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, w, h, hParent, NULL, hInst, NULL);
	if (!hDlg) return 0;
	SetWindowLong(hDlg, GWL_USERDATA, (LONG)&st);

	memset(&lf, 0, sizeof(lf));
	lf.lfHeight = -ov_sc(11, dpi);
	lf.lfCharSet = DEFAULT_CHARSET;
	wcsncpy(lf.lfFaceName, L"Tahoma", LF_FACESIZE - 1);
	hfont = CreateFontIndirectW(&lf);

	for (k = 0; k < WMSSTV_OVERLAY_MAX_TEXT - 1 && cfg->callsign[k]; ++k) wcall[k] = (wchar_t)cfg->callsign[k];
	wcall[k] = L'\0';
	for (k = 0; k < WMSSTV_OVERLAY_MAX_TEXT - 1 && cfg->subtitle[k]; ++k) wsub[k] = (wchar_t)cfg->subtitle[k];
	wsub[k] = L'\0';

	{
		RECT crc;
		int pad = ov_sc(6, dpi), cw, lbl_w, ed_w, row_h = ov_sc(20, dpi), cy = pad, bw;
		GetClientRect(hDlg, &crc);
		cw = crc.right - pad * 2;
		if (cw < 100) cw = 100;
		lbl_w = (cw * 30) / 100;
		ed_w = cw - lbl_w - pad;
		bw = (cw - pad) / 2;
		ctrls[0] = CreateWindowW(L"STATIC", wmsstv_tr(STR_OV_CALLSIGN), WS_CHILD | WS_VISIBLE,
			pad, cy + 2, lbl_w, row_h, hDlg, NULL, hInst, NULL);
		st.h_call = CreateWindowW(L"EDIT", wcall, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
			pad + lbl_w + pad, cy, ed_w, row_h, hDlg, (HMENU)IDC_OV_CALL, hInst, NULL);
		cy += row_h + pad;
		ctrls[1] = CreateWindowW(L"STATIC", wmsstv_tr(STR_OV_SUBTITLE), WS_CHILD | WS_VISIBLE,
			pad, cy + 2, lbl_w, row_h, hDlg, NULL, hInst, NULL);
		st.h_sub = CreateWindowW(L"EDIT", wsub, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
			pad + lbl_w + pad, cy, ed_w, row_h, hDlg, (HMENU)IDC_OV_SUB, hInst, NULL);
		cy += row_h + pad;
		st.h_en = CreateWindowW(L"BUTTON", wmsstv_tr(STR_OV_ENABLE), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
			pad, cy, cw, row_h, hDlg, (HMENU)IDC_OV_EN, hInst, NULL);
		cy += row_h + 2;
		st.h_banner = CreateWindowW(L"BUTTON", wmsstv_tr(STR_OV_BANNER), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
			pad, cy, cw, row_h, hDlg, (HMENU)IDC_OV_BANNER, hInst, NULL);
		cy += row_h + pad;
		ctrls[2] = CreateWindowW(L"BUTTON", wmsstv_tr(STR_BTN_OK), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
			pad, cy, bw, row_h + 2, hDlg, (HMENU)IDC_OV_OK, hInst, NULL);
		ctrls[3] = CreateWindowW(L"BUTTON", wmsstv_tr(STR_BTN_CANCEL), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
			pad + bw + pad, cy, cw - bw - pad, row_h + 2, hDlg, (HMENU)IDC_OV_CANCEL, hInst, NULL);
		ctrls[4] = st.h_call; ctrls[5] = st.h_sub; ctrls[6] = st.h_en; ctrls[7] = st.h_banner;
	}
	if (hfont) for (i = 0; i < 8; ++i) SendMessage(ctrls[i], WM_SETFONT, (WPARAM)hfont, FALSE);

	SendMessage(st.h_en, BM_SETCHECK, cfg->enabled ? BST_CHECKED : BST_UNCHECKED, 0);
	SendMessage(st.h_banner, BM_SETCHECK, cfg->draw_banner ? BST_CHECKED : BST_UNCHECKED, 0);
	SetFocus(st.h_call);
	wmsstv_sh_sip_show(hDlg, 1);

	if (hParent) EnableWindow(hParent, FALSE);
	while (!st.done && GetMessage(&msg, NULL, 0, 0)) {
		if (!IsDialogMessageW(hDlg, &msg)) {
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
	}
	wmsstv_sh_sip_show(hDlg, 0);
	if (hParent) { EnableWindow(hParent, TRUE); SetForegroundWindow(hParent); }
	DestroyWindow(hDlg);
	if (hfont) DeleteObject(hfont);
	return st.accepted;
}

static int split_cmdline_w(const wchar_t *cmd, wchar_t args[6][MAX_PATH])
{
	int count = 0;
	const wchar_t *p = cmd;
	while (p && *p && count < 6) {
		int len = 0;
		while (*p == L' ' || *p == L'\t') ++p;
		if (!*p) break;
		if (*p == L'"') {
			++p;
			while (*p && *p != L'"' && len < MAX_PATH - 1) args[count][len++] = *p++;
			if (*p == L'"') ++p;
		} else {
			while (*p && *p != L' ' && *p != L'\t' && len < MAX_PATH - 1) args[count][len++] = *p++;
		}
		args[count][len] = L'\0';
		count++;
	}
	return count;
}

static wmsstv_sstv_mode_id_t parse_mode_w(const wchar_t *name)
{
	int i;
	char slug[32];
	size_t k;
	if (!name) return WMSSTV_MODE_MARTIN_M1;
	for (k = 0; k < 31 && name[k]; ++k) {
		wchar_t c = name[k];
		if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
		slug[k] = (c < 128) ? (char)c : '_';
	}
	slug[k] = '\0';
	for (i = 0; i < WMSSTV_MODE_COUNT; ++i) {
		const wmsstv_sstv_mode_spec_t *sp = wmsstv_sstv_get_mode_spec((wmsstv_sstv_mode_id_t)i);
		if (sp && strcmp(sp->short_name, slug) == 0) return sp->id;
	}
	return WMSSTV_MODE_MARTIN_M1;
}

static int run_smoke_decode(const wchar_t *in_wav, const wchar_t *out_png, const wchar_t *log_path)
{
	FILE *fp = _wfopen(log_path, L"w");
	wmsstv_sstv_session_t *sess;
	wmsstv_session_snapshot_t sn;
	wmsstv_large_alloc_stats_t lst;
	DWORD t0 = GetTickCount(), elapsed;
	int ok_dec = 0, ok_dib = 0, ok_png = 0, ok_reload = 0;
	const wmsstv_sstv_mode_spec_t *sp = NULL;

	wmsstv_dsp_init();
	sess = wmsstv_sstv_session_create(NULL, NULL, NULL);
	if (sess) {
		wmsstv_sstv_session_set_options(sess, 0, 0);
		ok_dec = wmsstv_sstv_session_decode_wav_w(sess, in_wav);
		wmsstv_sstv_session_get_snapshot(sess, &sn);
		sp = wmsstv_sstv_get_mode_spec(sn.active_mode);
		if (ok_dec && sn.rx_width > 0 && sn.rx_height > 0) {
			BITMAPINFO bmi;
			void *bits = NULL;
			HDC hdc = GetDC(NULL), mdc = CreateCompatibleDC(hdc);
			HBITMAP bmp;
			uint16_t fw = 0, fh = 0;
			memset(&bmi, 0, sizeof(bmi));
			bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
			bmi.bmiHeader.biWidth = sn.rx_width;
			bmi.bmiHeader.biHeight = -(LONG)sn.rx_height;
			bmi.bmiHeader.biPlanes = 1;
			bmi.bmiHeader.biBitCount = 24;
			bmi.bmiHeader.biCompression = BI_RGB;
			bmp = CreateDIBSection(mdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
			if (bmp && bits) {
				ok_dib = wmsstv_sstv_session_copy_frame_bgr(sess, 0, (uint8_t *)bits, sn.rx_width, sn.rx_height, &fw, &fh);
				DeleteObject(bmp);
			}
			if (mdc) DeleteDC(mdc);
			if (hdc) ReleaseDC(NULL, hdc);
			ok_png = wmsstv_sstv_session_save_rx_png_w(sess, out_png);
			if (ok_png) {
				uint8_t *chk = (uint8_t *)malloc(160U * 120U * 3U);
				if (chk) {
					ok_reload = wmsstv_img_load_and_fit_w(out_png, chk, 160, 120, 1);
					free(chk);
				}
			}
		}
		wmsstv_sstv_session_destroy(sess);
	}
	elapsed = GetTickCount() - t0;
	wmsstv_large_alloc_get_stats(&lst);
	wmsstv_dsp_shutdown();
	wmsstv_sh_shutdown();

	if (fp) {
		fprintf(fp, "=== WMSSTV CLI --smoke-decode ===\n");
		fprintf(fp, "Mode=%s Res=%ux%u Lines=%u/%u Elapsed=%lu ms\n",
			sp ? sp->name : "UNKNOWN", (unsigned)sn.rx_width, (unsigned)sn.rx_height,
			(unsigned)sn.rx_lines, (unsigned)sn.rx_height, (unsigned long)elapsed);
		fprintf(fp, "Checks: decode=%d dib24=%d save_png=%d reload_png=%d large_alloc_active=%u\n",
			ok_dec, ok_dib, ok_png, ok_reload, (unsigned)lst.active_count);
		fprintf(fp, "%s\n", (ok_dec && ok_dib && ok_png && ok_reload && lst.active_count == 0) ? "SMOKE_PASS" : "SMOKE_FAIL");
		fclose(fp);
	}
	return (ok_dec && ok_dib && ok_png && ok_reload && lst.active_count == 0) ? 0 : 1;
}

static int run_smoke_tx_card(const wchar_t *call_w, const wchar_t *mode_w, const wchar_t *out_wav, const wchar_t *log_path)
{
	FILE *fp = _wfopen(log_path, L"w");
	wmsstv_sstv_session_t *sess;
	wmsstv_overlay_cfg_t ocfg;
	wmsstv_sstv_mode_id_t mode = parse_mode_w(mode_w);
	const wmsstv_sstv_mode_spec_t *sp = wmsstv_sstv_get_mode_spec(mode);
	DWORD t0 = GetTickCount(), elapsed, fsize = 0;
	int ok_wav = 0;
	size_t i;

	wmsstv_dsp_init();
	sess = wmsstv_sstv_session_create(NULL, NULL, NULL);
	if (sess) {
		wmsstv_overlay_defaults(&ocfg);
		for (i = 0; i < WMSSTV_OVERLAY_MAX_TEXT - 1 && call_w[i]; ++i)
			ocfg.callsign[i] = (call_w[i] < 128) ? (char)call_w[i] : '?';
		ocfg.callsign[i] = '\0';
		strncpy(ocfg.subtitle, "WMSSTV TX SMOKE", WMSSTV_OVERLAY_MAX_TEXT - 1);
		wmsstv_sstv_session_set_overlay(sess, &ocfg);
		wmsstv_sstv_session_prepare_test_card(sess, mode);
		ok_wav = wmsstv_sstv_session_export_tx_wav_w(sess, mode, out_wav);
		wmsstv_sstv_session_destroy(sess);
	}
	if (ok_wav) {
		HANDLE hf = CreateFileW(out_wav, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		if (hf != INVALID_HANDLE_VALUE) { fsize = GetFileSize(hf, NULL); CloseHandle(hf); }
	}
	elapsed = GetTickCount() - t0;
	wmsstv_dsp_shutdown();
	wmsstv_sh_shutdown();

	if (fp) {
		fprintf(fp, "=== WMSSTV CLI --smoke-tx-card ===\n");
		fprintf(fp, "Mode=%s WavBytes=%lu Elapsed=%lu ms\n",
			sp ? sp->name : "UNKNOWN", (unsigned long)fsize, (unsigned long)elapsed);
		fprintf(fp, "%s\n", (ok_wav && fsize > 44000U) ? "SMOKE_PASS" : "SMOKE_FAIL");
		fclose(fp);
	}
	return (ok_wav && fsize > 44000U) ? 0 : 1;
}

extern "C" int sstv_view_try_cli_smoke(const wchar_t *cmd_line, int *out_exit)
{
	wchar_t (*args)[MAX_PATH];
	int argc, rc = 1, matched = 0;
	if (!cmd_line || !cmd_line[0]) return 0;
	if (wcsstr(cmd_line, L"--smoke-decode") == NULL && wcsstr(cmd_line, L"--smoke-tx-card") == NULL) {
		return 0;
	}
	args = (wchar_t (*)[MAX_PATH])calloc(6, sizeof(wchar_t) * MAX_PATH);
	if (!args) { if (out_exit) *out_exit = 2; return 1; }
	argc = split_cmdline_w(cmd_line, args);
	if (argc >= 4 && wcscmp(args[0], L"--smoke-decode") == 0) {
		rc = run_smoke_decode(args[1], args[2], args[3]);
		matched = 1;
	} else if (argc >= 5 && wcscmp(args[0], L"--smoke-tx-card") == 0) {
		rc = run_smoke_tx_card(args[1], args[2], args[3], args[4]);
		matched = 1;
	}
	free(args);
	if (matched && out_exit) *out_exit = rc;
	return matched;
}

extern "C" int wmsstv_capture_hwnd_to_png_w(HWND hWnd, const wchar_t *out_png_path)
{
	RECT rc;
	int w, h, x, y, stride;
	HDC wdc, mdc;
	BITMAPINFO bmi;
	HBITMAP bmp, oldb;
	void *bits = NULL;
	uint8_t *rgb;
	int ok = 0;

	if (!hWnd || !out_png_path) return 0;
	SetForegroundWindow(hWnd);
	BringWindowToTop(hWnd);
	InvalidateRect(hWnd, NULL, TRUE);
	UpdateWindow(hWnd);
	Sleep(150);
	if (!GetClientRect(hWnd, &rc)) return 0;
	w = rc.right - rc.left;
	h = rc.bottom - rc.top;
	if (w <= 0 || h <= 0 || w > 2048 || h > 2048) return 0;

	wdc = GetDC(hWnd);
	if (!wdc) return 0;
	mdc = CreateCompatibleDC(wdc);
	memset(&bmi, 0, sizeof(bmi));
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = w;
	bmi.bmiHeader.biHeight = -h;
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 24;
	bmi.bmiHeader.biCompression = BI_RGB;
	bmp = CreateDIBSection(mdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
	if (mdc && bmp && bits) {
		oldb = (HBITMAP)SelectObject(mdc, bmp);
		BitBlt(mdc, 0, 0, w, h, wdc, 0, 0, SRCCOPY);
		SelectObject(mdc, oldb);

		stride = ((w * 3) + 3) & ~3;
		rgb = (uint8_t *)malloc((size_t)w * (size_t)h * 3U);
		if (rgb) {
			const uint8_t *src = (const uint8_t *)bits;
			for (y = 0; y < h; ++y) {
				const uint8_t *sr = src + (size_t)y * (size_t)stride;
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
		DeleteObject(bmp);
	}
	if (mdc) DeleteDC(mdc);
	ReleaseDC(hWnd, wdc);
	return ok;
}

extern "C" void wmsstv_show_about_dialog(HWND hParent, HINSTANCE hInst)
{
	const wmsstv_cpu_info_t *ci = wmsstv_cpu_get_info();
	const wmsstv_dsp_vtable_t *vt = wmsstv_dsp_get_vtable();
	MEMORYSTATUS ms;
	wchar_t arch_w[32], be_w[48], dll_w[64], msg[640];
	size_t i;
	(void)hInst;

	memset(&ms, 0, sizeof(ms));
	ms.dwLength = sizeof(ms);
	GlobalMemoryStatus(&ms);

	for (i = 0; i < 31 && ci->arch_name[i]; ++i) arch_w[i] = (wchar_t)ci->arch_name[i];
	arch_w[i] = L'\0';
	for (i = 0; i < 47 && vt->backend_name[i]; ++i) be_w[i] = (wchar_t)vt->backend_name[i];
	be_w[i] = L'\0';
	{
		const char *dn = wmsstv_dsp_get_loaded_dll();
		for (i = 0; i < 63 && dn[i]; ++i) dll_w[i] = (wchar_t)dn[i];
		dll_w[i] = L'\0';
	}

	_snwprintf(msg, 639,
		wmsstv_tr(STR_ABOUT_BODY_FMT),
		WMSSTV_VER_DISPLAY_W,
		arch_w, (unsigned)ci->os_reported_mask, (unsigned)ci->seh_verified_mask,
		be_w, dll_w,
		wmsstv_sh_is_aygshell_available() ? wmsstv_tr(STR_ABOUT_SHELL_AYG) : wmsstv_tr(STR_ABOUT_SHELL_CE5),
		wmsstv_i18n_current_name_w(),
		(unsigned long)(ms.dwAvailPhys / 1024U), (unsigned long)(ms.dwTotalPhys / 1024U),
		(unsigned long)(ms.dwAvailVirtual / 1024U), (unsigned long)(ms.dwTotalVirtual / 1024U));
	msg[639] = L'\0';
	MessageBoxW(hParent, msg, wmsstv_tr(STR_ABOUT_TITLE), MB_OK | MB_ICONINFORMATION);
}
