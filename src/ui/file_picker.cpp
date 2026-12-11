/*
 * file_picker.cpp -- Self-contained D-Pad & touch modal file browser
 *
 * Works identically on WM5/WM6 Standard (no commdlg.dll), CE5, WM6 Pro, and Win32.
 * Strictly VC++ 9.0 (C++98) compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#include "file_picker.h"
#include "../common/i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FP_DLG_CLASS  L"WMSSTV_FILE_PICKER"
#define IDC_FP_PATH   4401
#define IDC_FP_LIST   4402
#define IDC_FP_UP     4403
#define IDC_FP_OK     IDOK
#define IDC_FP_CANCEL IDCANCEL

struct fp_state_t {
	HWND           h_path;
	HWND           h_list;
	const wchar_t *exts;
	wchar_t        cur_dir[MAX_PATH];
	wchar_t       *out_path;
	DWORD          max_chars;
	int            done;
	int            accepted;
};

static int fp_sc(int px, int dpi) { return (px * dpi + 48) / 96; }

static int ext_matches(const wchar_t *fname, const wchar_t *exts)
{
	const wchar_t *dot, *p;
	if (!exts || !exts[0]) return 1;
	dot = wcsrchr(fname, L'.');
	if (!dot || !dot[1]) return 0;
	++dot;
	p = exts;
	while (*p) {
		const wchar_t *semi = p;
		size_t n = 0, i;
		int eq = 1;
		while (*semi && *semi != L';') ++semi;
		n = (size_t)(semi - p);
		if (wcslen(dot) == n) {
			for (i = 0; i < n; ++i) {
				wchar_t a = dot[i], b = p[i];
				if (a >= L'A' && a <= L'Z') a = (wchar_t)(a - L'A' + L'a');
				if (b >= L'A' && b <= L'Z') b = (wchar_t)(b - L'A' + L'a');
				if (a != b) { eq = 0; break; }
			}
			if (eq) return 1;
		}
		p = (*semi == L';') ? (semi + 1) : semi;
	}
	return 0;
}

static void fp_populate(struct fp_state_t *st)
{
	wchar_t pat[MAX_PATH], item[MAX_PATH];
	WIN32_FIND_DATAW fd;
	HANDLE hf;
	int is_root;
	SendMessageW(st->h_list, LB_RESETCONTENT, 0, 0);
	SetWindowTextW(st->h_path, st->cur_dir);
	is_root = (wcscmp(st->cur_dir, L"\\") == 0);
	if (!is_root) SendMessageW(st->h_list, LB_ADDSTRING, 0, (LPARAM)L"[..]");

	_snwprintf(pat, MAX_PATH - 1, L"%s%s*", st->cur_dir, is_root ? L"" : L"\\");
	pat[MAX_PATH - 1] = L'\0';

	/* Pass 1: directories */
	hf = FindFirstFileW(pat, &fd);
	if (hf != INVALID_HANDLE_VALUE) {
		do {
			if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
			    wcscmp(fd.cFileName, L".") != 0 && wcscmp(fd.cFileName, L"..") != 0) {
				_snwprintf(item, MAX_PATH - 1, L"[%s]", fd.cFileName);
				item[MAX_PATH - 1] = L'\0';
				SendMessageW(st->h_list, LB_ADDSTRING, 0, (LPARAM)item);
			}
		} while (FindNextFileW(hf, &fd));
		FindClose(hf);
	}
	/* Pass 2: matching files */
	hf = FindFirstFileW(pat, &fd);
	if (hf != INVALID_HANDLE_VALUE) {
		do {
			if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && ext_matches(fd.cFileName, st->exts)) {
				SendMessageW(st->h_list, LB_ADDSTRING, 0, (LPARAM)fd.cFileName);
			}
		} while (FindNextFileW(hf, &fd));
		FindClose(hf);
	}
	if (SendMessageW(st->h_list, LB_GETCOUNT, 0, 0) > 0) {
		SendMessageW(st->h_list, LB_SETCURSEL, 0, 0);
	}
}

static void fp_go_up(struct fp_state_t *st)
{
	wchar_t *sl;
	if (wcscmp(st->cur_dir, L"\\") == 0) return;
	sl = wcsrchr(st->cur_dir, L'\\');
	if (!sl || sl == st->cur_dir) wcscpy(st->cur_dir, L"\\");
	else *sl = L'\0';
	fp_populate(st);
}

static void fp_activate_selected(struct fp_state_t *st)
{
	wchar_t text[MAX_PATH];
	int sel = (int)SendMessageW(st->h_list, LB_GETCURSEL, 0, 0);
	size_t len;
	int is_root;
	if (sel < 0) return;
	text[0] = L'\0';
	SendMessageW(st->h_list, LB_GETTEXT, (WPARAM)sel, (LPARAM)text);
	len = wcslen(text);
	if (len == 0) return;
	if (wcscmp(text, L"[..]") == 0) {
		fp_go_up(st);
		return;
	}
	is_root = (wcscmp(st->cur_dir, L"\\") == 0);
	if (text[0] == L'[' && len > 2 && text[len - 1] == L']') {
		wchar_t next_dir[MAX_PATH];
		text[len - 1] = L'\0';
		_snwprintf(next_dir, MAX_PATH - 1, L"%s%s%s", st->cur_dir, is_root ? L"" : L"\\", text + 1);
		next_dir[MAX_PATH - 1] = L'\0';
		wcsncpy(st->cur_dir, next_dir, MAX_PATH - 1);
		st->cur_dir[MAX_PATH - 1] = L'\0';
		fp_populate(st);
		return;
	}
	_snwprintf(st->out_path, st->max_chars - 1, L"%s%s%s", st->cur_dir, is_root ? L"" : L"\\", text);
	st->out_path[st->max_chars - 1] = L'\0';
	st->accepted = 1;
	st->done = 1;
}

static LRESULT CALLBACK FpDlgProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	struct fp_state_t *st = (struct fp_state_t *)GetWindowLong(hWnd, GWL_USERDATA);
	switch (msg) {
	case WM_COMMAND:
		if (st) {
			int id = LOWORD(wParam), code = HIWORD(wParam);
			if (id == IDC_FP_OK || (id == IDC_FP_LIST && code == LBN_DBLCLK)) {
				fp_activate_selected(st);
				return 0;
			}
			if (id == IDC_FP_UP) { fp_go_up(st); return 0; }
			if (id == IDC_FP_CANCEL) { st->done = 1; return 0; }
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

extern "C" int wmsstv_pick_file_builtin_w(
	HWND hParent, HINSTANCE hInst,
	const wchar_t *title, const wchar_t *exts,
	wchar_t *out_path, DWORD max_chars)
{
	WNDCLASSW wc;
	struct fp_state_t *st;
	HWND hDlg, ctrls[5];
	HDC dc;
	LOGFONTW lf;
	HFONT hfont;
	RECT prc, crc;
	int dpi = 96, sw, sh, w, h, x = 4, y = 16, i, accepted;
	MSG msg;

	if (!out_path || max_chars < 8) return 0;
	st = (struct fp_state_t *)calloc(1, sizeof(struct fp_state_t));
	if (!st) return 0;
	st->exts = exts;
	st->out_path = out_path;
	st->max_chars = max_chars;
#ifdef _WIN32_WCE
	if (GetFileAttributesW(L"\\My Documents") != 0xFFFFFFFFUL) wcscpy(st->cur_dir, L"\\My Documents");
	else wcscpy(st->cur_dir, L"\\");
#else
	wcscpy(st->cur_dir, L"C:\\");
#endif

	dc = GetDC(hParent);
	if (dc) { dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(hParent, dc); }
	if (dpi < 72) dpi = 96;
	sw = GetSystemMetrics(SM_CXSCREEN); sh = GetSystemMetrics(SM_CYSCREEN);
	w = fp_sc(232, dpi); h = fp_sc(236, dpi);
	if (sw > 40 && w > sw - 6) w = sw - 6;
	if (sh > 60 && h > sh - 28) h = sh - 28;
	if (hParent && GetWindowRect(hParent, &prc)) {
		x = prc.left + ((prc.right - prc.left) - w) / 2;
		y = prc.top + ((prc.bottom - prc.top) - h) / 2;
		if (x < 2) x = 2;
		if (y < 2) y = 2;
	}

	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = FpDlgProc;
	wc.hInstance = hInst;
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.lpszClassName = FP_DLG_CLASS;
	RegisterClassW(&wc);

	hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, FP_DLG_CLASS, title ? title : L"Select File",
		WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, w, h, hParent, NULL, hInst, NULL);
	if (!hDlg) { free(st); return 0; }
	SetWindowLong(hDlg, GWL_USERDATA, (LONG)st);

	memset(&lf, 0, sizeof(lf));
	{
		int fpx = fp_sc(11, dpi);
		if (sw > 0 && sw <= 240 && fpx > 12) fpx = 12;
		lf.lfHeight = -fpx;
	}
	lf.lfCharSet = DEFAULT_CHARSET;
	wcsncpy(lf.lfFaceName, L"Tahoma", LF_FACESIZE - 1);
	hfont = CreateFontIndirectW(&lf);

	GetClientRect(hDlg, &crc);
	{
		int pad = 4, cw = crc.right - pad * 2, ch = crc.bottom - pad * 2;
		int row_h = (ch < 200) ? 20 : fp_sc(22, dpi);
		int list_h = ch - row_h * 2 - pad * 2;
		int bw = (cw - pad * 2) / 3;
		if (list_h < 40) list_h = 40;
		st->h_path = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
			pad, pad, cw, row_h - 2, hDlg, (HMENU)IDC_FP_PATH, hInst, NULL);
		st->h_list = CreateWindowW(L"LISTBOX", L"",
			WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY,
			pad, pad + row_h, cw, list_h, hDlg, (HMENU)IDC_FP_LIST, hInst, NULL);
		ctrls[0] = CreateWindowW(L"BUTTON", L"..", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
			pad, pad + row_h + list_h + pad, bw, row_h, hDlg, (HMENU)IDC_FP_UP, hInst, NULL);
		ctrls[1] = CreateWindowW(L"BUTTON", wmsstv_tr(STR_BTN_OK), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
			pad + bw + pad, pad + row_h + list_h + pad, bw, row_h, hDlg, (HMENU)IDC_FP_OK, hInst, NULL);
		ctrls[2] = CreateWindowW(L"BUTTON", wmsstv_tr(STR_BTN_CANCEL), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
			pad + (bw + pad) * 2, pad + row_h + list_h + pad, cw - (bw + pad) * 2, row_h, hDlg, (HMENU)IDC_FP_CANCEL, hInst, NULL);
		ctrls[3] = st->h_path; ctrls[4] = st->h_list;
	}
	if (hfont) for (i = 0; i < 5; ++i) SendMessage(ctrls[i], WM_SETFONT, (WPARAM)hfont, FALSE);
	fp_populate(st);
	SetFocus(st->h_list);

	if (hParent) EnableWindow(hParent, FALSE);
	while (!st->done && GetMessage(&msg, NULL, 0, 0)) {
		if (msg.message == WM_KEYDOWN) {
			if (msg.wParam == VK_RETURN) { fp_activate_selected(st); continue; }
			if (msg.wParam == VK_ESCAPE) { st->done = 1; continue; }
			if (msg.wParam == VK_BACK) { fp_go_up(st); continue; }
		}
		if (!IsDialogMessageW(hDlg, &msg)) {
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
	}
	if (hParent) { EnableWindow(hParent, TRUE); SetForegroundWindow(hParent); }
	accepted = st->accepted;
	DestroyWindow(hDlg);
	if (hfont) DeleteObject(hfont);
	free(st);
	return accepted;
}
