/*
 * file_picker.h -- Self-contained D-Pad & touch modal file browser for WinCE/WM
 *
 * Required on WM5/WM6 Standard (Smartphone) and stripped WinCE 5.0 images where
 * \Windows\commdlg.dll is absent and GetOpenFileNameW fails silently.
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_FILE_PICKER_H
#define WMSSTV_FILE_PICKER_H

#include "../common/compat_types.h"
#include <windows.h>

WMSSTV_EXTERN_C_BEGIN

/* Show modal file browser filtered by semicolon-separated extensions (e.g. "jpg;jpeg;png;bmp" or "wav").
 * Returns 1 if a file was chosen (copied to out_path), 0 if cancelled. */
int wmsstv_pick_file_builtin_w(
	HWND hParent, HINSTANCE hInst,
	const wchar_t *title, const wchar_t *exts,
	wchar_t *out_path, DWORD max_chars);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_FILE_PICKER_H */
