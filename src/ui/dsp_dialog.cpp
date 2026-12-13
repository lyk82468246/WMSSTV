/*
 * dsp_dialog.cpp -- Programmatic high-DPI DSP Acceleration & Benchmark dialog
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#include "dsp_dialog.h"
#include "../common/i18n.h"
#include "../dsp_hal/plugin_loader.h"
#include <stdio.h>
#include <string.h>

#define DSP_DLG_CLASS   L"WMSSTV_DSP_DLG"
#define IDC_DSP_INFO    4301
#define IDC_DSP_COMBO   4302
#define IDC_DSP_APPLY   4303
#define IDC_DSP_BENCH   4304
#define IDC_DSP_RESULT  4305
#define IDC_DSP_CLOSE   IDCANCEL

struct dsp_dlg_state_t {
	HWND h_info;
	HWND h_combo;
	HWND h_result;
	int  done;
};

static int sc_dpi(int px, int dpi) { return (px * dpi + 48) / 96; }

static void ascii_to_wide(const char *s, wchar_t *w, size_t max_w)
{
	size_t i;
	if (!w || max_w == 0) return;
	if (!s) { w[0] = L'\0'; return; }
	for (i = 0; i < max_w - 1 && s[i]; ++i) w[i] = (s[i] < 128) ? (wchar_t)s[i] : L'?';
	w[i] = L'\0';
}

static void refresh_info_text(struct dsp_dlg_state_t *st)
{
	const wmsstv_cpu_info_t *ci = wmsstv_cpu_get_info();
	const wmsstv_dsp_vtable_t *vt = wmsstv_dsp_get_vtable();
	wchar_t arch_w[32], be_w[48], dll_w[64], rsn_w[64], buf[384];

	ascii_to_wide(ci->arch_name, arch_w, 32);
	ascii_to_wide(vt->backend_name, be_w, 48);
	ascii_to_wide(wmsstv_dsp_get_loaded_dll(), dll_w, 64);
	ascii_to_wide(wmsstv_dsp_get_last_reason(), rsn_w, 64);

	_snwprintf(buf, 383,
		wmsstv_tr(STR_DSP_INFO_FMT),
		arch_w, (unsigned)ci->os_reported_mask, (unsigned)ci->seh_verified_mask,
		be_w, dll_w, rsn_w);
	buf[383] = L'\0';
	SetWindowTextW(st->h_info, buf);
}

static void run_dialog_benchmark(struct dsp_dlg_state_t *st)
{
	wmsstv_dsp_bench_result_t base_r, act_r;
	const wmsstv_dsp_vtable_t *gen = wmsstv_dsp_get_generic_vtable();
	const wmsstv_dsp_vtable_t *act = wmsstv_dsp_get_vtable();
	wchar_t be_w[48], buf[384];
	double spd_demod = 1.0, spd_fft = 1.0;

	SetWindowTextW(st->h_result, wmsstv_tr(STR_DSP_BENCH_RUNNING));
	UpdateWindow(st->h_result);

	wmsstv_dsp_run_microbench(gen, 22U, &base_r);
	if (act->sstv_fm_demod == gen->sstv_fm_demod && act->fft256_mag == gen->fft256_mag) {
		act_r = base_r;
	} else {
		wmsstv_dsp_run_microbench(act, 22U, &act_r);
	}
	if (act_r.demod_ms > 0U && base_r.demod_ms > 0U) {
		spd_demod = (double)base_r.demod_ms / (double)act_r.demod_ms;
	}
	if (act_r.fft_ms > 0U && base_r.fft_ms > 0U) {
		spd_fft = (double)base_r.fft_ms / (double)act_r.fft_ms;
	}
	ascii_to_wide(act->backend_name, be_w, 48);
	_snwprintf(buf, 383,
		wmsstv_tr(STR_DSP_BENCH_FMT),
		base_r.audio_sec, (unsigned long)base_r.demod_ms, base_r.demod_rtf,
		(unsigned long)base_r.fft_ms, (unsigned long)base_r.dds_ms,
		be_w, (unsigned long)act_r.demod_ms, act_r.demod_rtf,
		(unsigned long)act_r.fft_ms, (unsigned long)act_r.dds_ms,
		spd_demod, spd_fft);
	buf[383] = L'\0';
	SetWindowTextW(st->h_result, buf);
}

static const wmsstv_dsp_pref_t kDspComboPrefs[7] = {
	WMSSTV_DSP_PREF_AUTO,
	WMSSTV_DSP_PREF_BUILTIN,
	WMSSTV_DSP_PREF_ARMV5TE,
	WMSSTV_DSP_PREF_ARMV6,
	WMSSTV_DSP_PREF_VFPV2,
	WMSSTV_DSP_PREF_ARMV7,
	WMSSTV_DSP_PREF_X86_FP
};

static int pref_to_combo_idx(wmsstv_dsp_pref_t p)
{
	int i;
	for (i = 0; i < 7; ++i) {
		if (kDspComboPrefs[i] == p) return i;
	}
	return 0;
}

static LRESULT CALLBACK DspDlgProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	struct dsp_dlg_state_t *st = (struct dsp_dlg_state_t *)GetWindowLong(hWnd, GWL_USERDATA);
	switch (msg) {
	case WM_COMMAND:
		if (st && LOWORD(wParam) == IDC_DSP_APPLY) {
			int sel = (int)SendMessage(st->h_combo, CB_GETCURSEL, 0, 0);
			wmsstv_dsp_pref_t pref = (sel >= 0 && sel < 7) ? kDspComboPrefs[sel] : WMSSTV_DSP_PREF_AUTO;
			if (!wmsstv_dsp_loader_apply(pref, 1)) {
				wchar_t rsn[64], msgw[192];
				ascii_to_wide(wmsstv_dsp_get_last_reason(), rsn, 64);
				_snwprintf(msgw, 191, wmsstv_tr(STR_DSP_REJECT_FMT), rsn);
				msgw[191] = L'\0';
				MessageBoxW(hWnd, msgw, wmsstv_tr(STR_DSP_REJECT_TITLE), MB_OK | MB_ICONEXCLAMATION);
			}
			refresh_info_text(st);
			return 0;
		}
		if (st && LOWORD(wParam) == IDC_DSP_BENCH) {
			run_dialog_benchmark(st);
			return 0;
		}
		if (st && LOWORD(wParam) == IDC_DSP_CLOSE) {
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

extern "C" void wmsstv_show_dsp_dialog(HWND hParent, HINSTANCE hInst)
{
	WNDCLASSW wc;
	struct dsp_dlg_state_t st;
	HDC dc;
	LOGFONTW lf;
	HFONT hfont;
	HWND hDlg, ctrls[6];
	RECT prc;
	int dpi = 96, w, h, x = 8, y = 24, pad, i;
	MSG msg;

	dc = GetDC(hParent);
	if (dc) { dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(hParent, dc); }
	if (dpi < 72) dpi = 96;

	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = DspDlgProc;
	wc.hInstance = hInst;
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.lpszClassName = DSP_DLG_CLASS;
	RegisterClassW(&wc);

	w = sc_dpi(234, dpi); h = sc_dpi(246, dpi); pad = sc_dpi(6, dpi);
	{
		int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
		if (sw > 40 && w > sw - 8) w = sw - 8;
		if (sh > 60 && h > sh - 32) h = sh - 32;
	}
	if (hParent && GetWindowRect(hParent, &prc)) {
		x = prc.left + ((prc.right - prc.left) - w) / 2;
		y = prc.top + ((prc.bottom - prc.top) - h) / 2;
		if (x < 0) x = 2;
		if (y < 0) y = 20;
	}

	memset(&st, 0, sizeof(st));
	hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, DSP_DLG_CLASS, wmsstv_tr(STR_DSP_TITLE),
		WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, w, h, hParent, NULL, hInst, NULL);
	if (!hDlg) return;
	SetWindowLong(hDlg, GWL_USERDATA, (LONG)&st);

	memset(&lf, 0, sizeof(lf));
	lf.lfHeight = -sc_dpi(11, dpi);
	lf.lfCharSet = DEFAULT_CHARSET;
	wcsncpy(lf.lfFaceName, L"Tahoma", LF_FACESIZE - 1);
	hfont = CreateFontIndirectW(&lf);

	{
		RECT rc; GetClientRect(hDlg, &rc);
		int cw = rc.right - pad * 2, cy = pad;
		int h_info = sc_dpi(48, dpi), h_row = sc_dpi(22, dpi), h_res = sc_dpi(72, dpi);
		int bw = (cw - pad) / 2;
		st.h_info = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE, pad, cy, cw, h_info, hDlg, (HMENU)IDC_DSP_INFO, hInst, NULL);
		cy += h_info + pad;
		st.h_combo = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
			pad, cy, cw, sc_dpi(140, dpi), hDlg, (HMENU)IDC_DSP_COMBO, hInst, NULL);
		cy += h_row + pad;
		ctrls[0] = CreateWindowW(L"BUTTON", wmsstv_tr(STR_DSP_APPLY), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, pad, cy, bw, h_row, hDlg, (HMENU)IDC_DSP_APPLY, hInst, NULL);
		ctrls[1] = CreateWindowW(L"BUTTON", wmsstv_tr(STR_DSP_RUN_BENCH), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, pad + bw + pad, cy, cw - bw - pad, h_row, hDlg, (HMENU)IDC_DSP_BENCH, hInst, NULL);
		cy += h_row + pad;
		st.h_result = CreateWindowW(L"STATIC", wmsstv_tr(STR_DSP_BENCH_PROMPT),
			WS_CHILD | WS_VISIBLE | WS_BORDER, pad, cy, cw, h_res, hDlg, (HMENU)IDC_DSP_RESULT, hInst, NULL);
		cy += h_res + pad;
		ctrls[2] = CreateWindowW(L"BUTTON", wmsstv_tr(STR_DSP_CLOSE), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
			pad + (cw - sc_dpi(76, dpi)) / 2, cy, sc_dpi(76, dpi), h_row, hDlg, (HMENU)IDC_DSP_CLOSE, hInst, NULL);
		ctrls[3] = st.h_info; ctrls[4] = st.h_combo; ctrls[5] = st.h_result;
	}

	SendMessageW(st.h_combo, CB_ADDSTRING, 0, (LPARAM)wmsstv_tr(STR_DSP_PREF_AUTO));
	SendMessageW(st.h_combo, CB_ADDSTRING, 0, (LPARAM)wmsstv_tr(STR_DSP_PREF_FIXED));
	SendMessageW(st.h_combo, CB_ADDSTRING, 0, (LPARAM)wmsstv_tr(STR_DSP_PREF_ARMV5TE));
	SendMessageW(st.h_combo, CB_ADDSTRING, 0, (LPARAM)wmsstv_tr(STR_DSP_PREF_ARMV6));
	SendMessageW(st.h_combo, CB_ADDSTRING, 0, (LPARAM)wmsstv_tr(STR_DSP_PREF_VFPV2));
	SendMessageW(st.h_combo, CB_ADDSTRING, 0, (LPARAM)wmsstv_tr(STR_DSP_PREF_ARMV7));
	SendMessageW(st.h_combo, CB_ADDSTRING, 0, (LPARAM)wmsstv_tr(STR_DSP_PREF_X86_FP));
	SendMessageW(st.h_combo, CB_SETCURSEL, (WPARAM)pref_to_combo_idx(wmsstv_dsp_loader_get_pref()), 0);
	if (hfont) for (i = 0; i < 6; ++i) SendMessage(ctrls[i], WM_SETFONT, (WPARAM)hfont, FALSE);
	refresh_info_text(&st);

	SetFocus(st.h_combo);
	if (hParent) EnableWindow(hParent, FALSE);
	while (!st.done && GetMessage(&msg, NULL, 0, 0)) {
		if (!IsDialogMessageW(hDlg, &msg)) {
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
	}
	if (hParent) { EnableWindow(hParent, TRUE); SetForegroundWindow(hParent); }
	DestroyWindow(hDlg);
	if (hfont) DeleteObject(hfont);
}
