/*
 * ini_config.cpp -- Zero-dependency portable INI persistence (<exe_dir>\wmsstv.ini)
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#include "ini_config.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ascii_icmp(const char *a, const char *b)
{
	while (*a && *b) {
		char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a - 'A' + 'a') : *a;
		char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b - 'A' + 'a') : *b;
		if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
		++a; ++b;
	}
	return (int)(unsigned char)(*a) - (int)(unsigned char)(*b);
}

static char *trim_inplace(char *s)
{
	size_t n;
	while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
	n = strlen(s);
	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
		s[--n] = '\0';
	}
	return s;
}

static const char *backend_to_ini(int b)
{
	switch (b) {
	case 1: return "FIXED";
	case 2: return "ARMV5TE";
	case 3: return "VFPV2";
	case 4: return "ARMV7";
	case 5: return "X86_FP";
	case 6: return "ARMV6";
	default: return "AUTO";
	}
}

static int ini_to_backend(const char *v)
{
	if (!v) return 0;
	if (ascii_icmp(v, "FIXED") == 0 || ascii_icmp(v, "builtin") == 0) return 1;
	if (ascii_icmp(v, "ARMV5TE") == 0) return 2;
	if (ascii_icmp(v, "VFPV2") == 0)   return 3;
	if (ascii_icmp(v, "ARMV7") == 0)   return 4;
	if (ascii_icmp(v, "X86_FP") == 0)  return 5;
	if (ascii_icmp(v, "ARMV6") == 0)   return 6;
	return 0;
}

extern "C" void wmsstv_config_defaults(wmsstv_app_config_t *cfg)
{
	if (!cfg) return;
	memset(cfg, 0, sizeof(*cfg));
	cfg->default_workspace_sstv = 1;
	cfg->keep_backlight         = 1;
	cfg->auto_save_rx           = 1;
	strncpy(cfg->language, "auto", WMSSTV_INI_LANG_MAX - 1);
	cfg->language[WMSSTV_INI_LANG_MAX - 1] = '\0';
	cfg->default_mode           = -1; /* Auto VIS */
	cfg->sample_rate            = 11025;
	cfg->manual_slant_ppm       = 0;
	cfg->manual_freq_offset_hz  = 0;
	strncpy(cfg->callsign, "N0CALL", WMSSTV_INI_TEXT_MAX - 1);
	strncpy(cfg->subtitle, "WMSSTV", WMSSTV_INI_TEXT_MAX - 1);
	cfg->overlay_enabled        = 1;
	cfg->image_fit_mode         = 1; /* 1=crop */
	cfg->preferred_backend      = 0; /* AUTO */
}

extern "C" int wmsstv_config_default_path_w(wchar_t *out_path, size_t max_chars)
{
	wchar_t *slash;
	DWORD len;
	if (!out_path || max_chars < 32U) return 0;
	len = GetModuleFileNameW(NULL, out_path, (DWORD)(max_chars - 20U));
	if (len == 0 || len >= max_chars - 20U) return 0;
	slash = wcsrchr(out_path, L'\\');
	if (!slash) return 0;
	slash[1] = L'\0';
	wcscat(out_path, L"wmsstv.ini");
	return 1;
}

static void apply_kv(wmsstv_app_config_t *cfg, const char *sec, const char *key, const char *val)
{
	if (ascii_icmp(sec, "General") == 0) {
		if (ascii_icmp(key, "DefaultWorkspace") == 0)
			cfg->default_workspace_sstv = (ascii_icmp(val, "DIGI") == 0) ? 0 : 1;
		else if (ascii_icmp(key, "KeepBacklight") == 0)
			cfg->keep_backlight = atoi(val) ? 1 : 0;
		else if (ascii_icmp(key, "AutoSaveRx") == 0)
			cfg->auto_save_rx = atoi(val) ? 1 : 0;
		else if (ascii_icmp(key, "Language") == 0 && val[0] != '\0') {
			strncpy(cfg->language, val, WMSSTV_INI_LANG_MAX - 1);
			cfg->language[WMSSTV_INI_LANG_MAX - 1] = '\0';
		}
	} else if (ascii_icmp(sec, "SSTV") == 0) {
		if (ascii_icmp(key, "DefaultMode") == 0) {
			int m = atoi(val);
			if (m >= -1 && m < 10) cfg->default_mode = m;
		} else if (ascii_icmp(key, "SampleRate") == 0) {
			int sr = atoi(val);
			if (sr == 8000 || sr == 11025 || sr == 16000 || sr == 22050) cfg->sample_rate = sr;
		} else if (ascii_icmp(key, "ManualSlantPpm") == 0) {
			cfg->manual_slant_ppm = atoi(val);
		} else if (ascii_icmp(key, "ManualFreqOffsetHz") == 0) {
			cfg->manual_freq_offset_hz = atoi(val);
		} else if (ascii_icmp(key, "Callsign") == 0) {
			strncpy(cfg->callsign, val, WMSSTV_INI_TEXT_MAX - 1);
			cfg->callsign[WMSSTV_INI_TEXT_MAX - 1] = '\0';
		} else if (ascii_icmp(key, "Subtitle") == 0) {
			strncpy(cfg->subtitle, val, WMSSTV_INI_TEXT_MAX - 1);
			cfg->subtitle[WMSSTV_INI_TEXT_MAX - 1] = '\0';
		} else if (ascii_icmp(key, "OverlayEnabled") == 0) {
			cfg->overlay_enabled = atoi(val) ? 1 : 0;
		} else if (ascii_icmp(key, "ImageFitMode") == 0) {
			int fm = atoi(val);
			if (ascii_icmp(val, "letterbox") == 0 || ascii_icmp(val, "fit") == 0) fm = 0;
			else if (ascii_icmp(val, "crop") == 0) fm = 1;
			else if (ascii_icmp(val, "stretch") == 0) fm = 2;
			if (fm >= 0 && fm <= 2) cfg->image_fit_mode = fm;
		}
	} else if (ascii_icmp(sec, "DSP") == 0) {
		if (ascii_icmp(key, "PreferredBackend") == 0 || ascii_icmp(key, "Backend") == 0) {
			cfg->preferred_backend = ini_to_backend(val);
		}
	}
}

static HANDLE open_ini_with_fallback(const wchar_t *path)
{
	HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hf != INVALID_HANDLE_VALUE) {
		DWORD sz = GetFileSize(hf, NULL);
		if (sz != INVALID_FILE_SIZE && sz > 0 && sz <= 65536U) return hf;
		CloseHandle(hf);
	}
	if (wcslen(path) + 5U < MAX_PATH) {
		wchar_t alt[MAX_PATH];
		_snwprintf(alt, MAX_PATH - 1, L"%s.bak", path); alt[MAX_PATH - 1] = L'\0';
		hf = CreateFileW(alt, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		if (hf != INVALID_HANDLE_VALUE) {
			DWORD sz = GetFileSize(hf, NULL);
			if (sz != INVALID_FILE_SIZE && sz > 0 && sz <= 65536U) return hf;
			CloseHandle(hf);
		}
		_snwprintf(alt, MAX_PATH - 1, L"%s.tmp", path); alt[MAX_PATH - 1] = L'\0';
		hf = CreateFileW(alt, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		if (hf != INVALID_HANDLE_VALUE) {
			DWORD sz = GetFileSize(hf, NULL);
			if (sz != INVALID_FILE_SIZE && sz > 0 && sz <= 65536U) return hf;
			CloseHandle(hf);
		}
	}
	return INVALID_HANDLE_VALUE;
}

extern "C" int wmsstv_config_load_w(wmsstv_app_config_t *cfg, const wchar_t *path_or_null)
{
	wchar_t path[MAX_PATH];
	HANDLE hf;
	DWORD fsize, got = 0;
	char *buf, *p, sec[32];

	if (!cfg) return 0;
	wmsstv_config_defaults(cfg);

	if (path_or_null && path_or_null[0] != L'\0') {
		wcsncpy(path, path_or_null, MAX_PATH - 1);
		path[MAX_PATH - 1] = L'\0';
	} else if (!wmsstv_config_default_path_w(path, MAX_PATH)) {
		return 0;
	}

	hf = open_ini_with_fallback(path);
	if (hf == INVALID_HANDLE_VALUE) return 0;
	fsize = GetFileSize(hf, NULL);
	if (fsize == INVALID_FILE_SIZE || fsize == 0 || fsize > 65536U) {
		CloseHandle(hf);
		return 0;
	}
	buf = (char *)malloc((size_t)fsize + 1U);
	if (!buf) { CloseHandle(hf); return 0; }
	if (!ReadFile(hf, buf, fsize, &got, NULL)) got = 0;
	CloseHandle(hf);
	buf[got] = '\0';

	sec[0] = '\0';
	p = buf;
	while (*p) {
		char *eol = p, *line;
		while (*eol && *eol != '\n' && *eol != '\r') ++eol;
		if (*eol) { *eol = '\0'; ++eol; while (*eol == '\n' || *eol == '\r') ++eol; }
		line = trim_inplace(p);
		if (line[0] == '[' && line[strlen(line) - 1] == ']') {
			size_t slen = strlen(line) - 2U;
			if (slen >= sizeof(sec)) slen = sizeof(sec) - 1U;
			memcpy(sec, line + 1, slen);
			sec[slen] = '\0';
		} else if (line[0] != '\0' && line[0] != ';' && line[0] != '#') {
			char *eq = strchr(line, '=');
			if (eq) {
				*eq = '\0';
				apply_kv(cfg, sec, trim_inplace(line), trim_inplace(eq + 1));
			}
		}
		p = eol;
	}
	free(buf);
	return 1;
}

extern "C" int wmsstv_config_save_w(const wmsstv_app_config_t *cfg, const wchar_t *path_or_null)
{
	wchar_t path[MAX_PATH];
	HANDLE hf;
	char *buf;
	DWORD wr = 0;
	int n;

	if (!cfg) return 0;
	if (path_or_null && path_or_null[0] != L'\0') {
		wcsncpy(path, path_or_null, MAX_PATH - 1);
		path[MAX_PATH - 1] = L'\0';
	} else if (!wmsstv_config_default_path_w(path, MAX_PATH)) {
		return 0;
	}
	buf = (char *)malloc(2048U);
	if (!buf) return 0;
	n = _snprintf(buf, 2047,
		"[General]\r\n"
		"DefaultWorkspace=%s\r\n"
		"KeepBacklight=%d\r\n"
		"AutoSaveRx=%d\r\n"
		"Language=%s\r\n\r\n"
		"[SSTV]\r\n"
		"DefaultMode=%d\r\n"
		"SampleRate=%ld\r\n"
		"ManualSlantPpm=%ld\r\n"
		"ManualFreqOffsetHz=%ld\r\n"
		"Callsign=%s\r\n"
		"Subtitle=%s\r\n"
		"OverlayEnabled=%d\r\n"
		"ImageFitMode=%d\r\n\r\n"
		"[DSP]\r\n"
		"PreferredBackend=%s\r\n",
		cfg->default_workspace_sstv ? "SSTV" : "DIGI",
		cfg->keep_backlight ? 1 : 0,
		cfg->auto_save_rx ? 1 : 0,
		cfg->language[0] ? cfg->language : "auto",
		cfg->default_mode,
		(long)cfg->sample_rate,
		(long)cfg->manual_slant_ppm,
		(long)cfg->manual_freq_offset_hz,
		cfg->callsign,
		cfg->subtitle,
		cfg->overlay_enabled ? 1 : 0,
		(cfg->image_fit_mode >= 0 && cfg->image_fit_mode <= 2) ? cfg->image_fit_mode : 1,
		backend_to_ini(cfg->preferred_backend));
	buf[2047] = '\0';
	if (n < 0) n = (int)strlen(buf);

	/* Crash-safe atomic swap: write .tmp -> Flush -> rotate old to .bak -> move .tmp into place. */
	if (wcslen(path) + 5U < MAX_PATH) {
		wchar_t tmp_p[MAX_PATH], bak_p[MAX_PATH];
		int wrote_ok = 0, had_orig = 0, moved_ok = 0;
		_snwprintf(tmp_p, MAX_PATH - 1, L"%s.tmp", path); tmp_p[MAX_PATH - 1] = L'\0';
		_snwprintf(bak_p, MAX_PATH - 1, L"%s.bak", path); bak_p[MAX_PATH - 1] = L'\0';
		hf = CreateFileW(tmp_p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (hf != INVALID_HANDLE_VALUE) {
			if (WriteFile(hf, buf, (DWORD)n, &wr, NULL) && wr == (DWORD)n) {
				FlushFileBuffers(hf);
				wrote_ok = 1;
			}
			CloseHandle(hf);
		}
		free(buf);
		if (!wrote_ok) { DeleteFileW(tmp_p); return 0; }
		DeleteFileW(bak_p);
		if (GetFileAttributesW(path) != 0xFFFFFFFFUL) {
			had_orig = MoveFileW(path, bak_p) ? 1 : 0;
			if (!had_orig) DeleteFileW(path);
		}
		moved_ok = MoveFileW(tmp_p, path) ? 1 : 0;
		if (moved_ok) {
			if (had_orig) DeleteFileW(bak_p);
			return 1;
		}
		if (had_orig) MoveFileW(bak_p, path);
		DeleteFileW(tmp_p);
		return 0;
	}

	hf = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hf == INVALID_HANDLE_VALUE) { free(buf); return 0; }
	WriteFile(hf, buf, (DWORD)n, &wr, NULL);
	FlushFileBuffers(hf);
	CloseHandle(hf);
	free(buf);
	return (wr == (DWORD)n) ? 1 : 0;
}
