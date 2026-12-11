/*
 * diag_log.cpp -- Bounded 128 KiB field diagnostic logger
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#include "diag_log.h"
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static CRITICAL_SECTION g_diag_cs;
static int              g_diag_cs_init = 0;
static HANDLE           g_diag_file = INVALID_HANDLE_VALUE;
static uint32_t         g_diag_bytes = 0;
static int              g_diag_enabled = 0;

static void write_raw_locked(const char *msg, uint32_t len)
{
	DWORD wr = 0;
	if (!msg || len == 0) return;
#ifdef _DEBUG
	{
		wchar_t wbuf[256];
		uint32_t i, lim = (len < 255U) ? len : 255U;
		for (i = 0; i < lim; ++i) wbuf[i] = (wchar_t)(unsigned char)msg[i];
		wbuf[lim] = L'\0';
		OutputDebugStringW(wbuf);
	}
#endif
	if (g_diag_file == INVALID_HANDLE_VALUE) return;
	if (g_diag_bytes + len > WMSSTV_DIAG_MAX_BYTES) {
		/* Cap reached: close file cleanly to protect WinCE object store. */
		CloseHandle(g_diag_file);
		g_diag_file = INVALID_HANDLE_VALUE;
		return;
	}
	if (!WriteFile(g_diag_file, msg, (DWORD)len, &wr, NULL) || wr != (DWORD)len) {
		CloseHandle(g_diag_file);
		g_diag_file = INVALID_HANDLE_VALUE;
	} else {
		g_diag_bytes += (uint32_t)wr;
	}
}

extern "C" void wmsstv_diag_begin_w(const wchar_t *path_or_null, int force_enable)
{
	wchar_t path[MAX_PATH];
	char hdr[160];
	int n;
#ifndef _DEBUG
	if (!force_enable) return;
#else
	(void)force_enable;
#endif
	if (!g_diag_cs_init) {
		InitializeCriticalSection(&g_diag_cs);
		g_diag_cs_init = 1;
	}
	EnterCriticalSection(&g_diag_cs);
	if (g_diag_file != INVALID_HANDLE_VALUE) {
		CloseHandle(g_diag_file);
		g_diag_file = INVALID_HANDLE_VALUE;
	}
	g_diag_bytes = 0;
	g_diag_enabled = 1;

	if (path_or_null && path_or_null[0] != L'\0') {
		wcsncpy(path, path_or_null, MAX_PATH - 1);
		path[MAX_PATH - 1] = L'\0';
	} else {
#ifdef _WIN32_WCE
		CreateDirectoryW(L"\\Temp", NULL);
		wcscpy(path, L"\\Temp\\wmsstv-debug.log");
#else
		wchar_t td[MAX_PATH];
		DWORD tlen = GetTempPathW(MAX_PATH - 24, td);
		if (tlen > 0 && tlen < MAX_PATH - 24) {
			_snwprintf(path, MAX_PATH - 1, L"%swmsstv-debug.log", td);
			path[MAX_PATH - 1] = L'\0';
		} else {
			wcscpy(path, L"wmsstv-debug.log");
		}
#endif
	}
	g_diag_file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
		NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	n = _snprintf(hdr, sizeof(hdr) - 1, "=== wmsstv diag-session pid=%lu tick=%lu cap=%u ===\r\n",
		(unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount(),
		(unsigned)WMSSTV_DIAG_MAX_BYTES);
	hdr[sizeof(hdr) - 1] = '\0';
	if (n > 0) write_raw_locked(hdr, (uint32_t)n);
	LeaveCriticalSection(&g_diag_cs);
}

extern "C" void wmsstv_diag_end(void)
{
	if (!g_diag_cs_init) return;
	EnterCriticalSection(&g_diag_cs);
	if (g_diag_file != INVALID_HANDLE_VALUE) {
		FlushFileBuffers(g_diag_file);
		CloseHandle(g_diag_file);
		g_diag_file = INVALID_HANDLE_VALUE;
	}
	g_diag_enabled = 0;
	LeaveCriticalSection(&g_diag_cs);
}

extern "C" int wmsstv_diag_is_enabled(void) { return g_diag_enabled; }
extern "C" uint32_t wmsstv_diag_bytes_written(void) { return g_diag_bytes; }

extern "C" void wmsstv_diag_logf(const char *tag, const char *fmt, ...)
{
	char body[256], line[320];
	va_list ap;
	int n;
	if (!g_diag_enabled || !g_diag_cs_init || !fmt) return;
	va_start(ap, fmt);
	_vsnprintf(body, sizeof(body) - 1, fmt, ap);
	va_end(ap);
	body[sizeof(body) - 1] = '\0';
	n = _snprintf(line, sizeof(line) - 1, "[%lu][%s] %s\r\n",
		(unsigned long)GetTickCount(), tag ? tag : "app", body);
	line[sizeof(line) - 1] = '\0';
	if (n <= 0) return;
	EnterCriticalSection(&g_diag_cs);
	write_raw_locked(line, (uint32_t)n);
	LeaveCriticalSection(&g_diag_cs);
}
