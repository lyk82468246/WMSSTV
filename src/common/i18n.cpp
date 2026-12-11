/*
 * i18n.cpp -- Extensible UTF-8/UTF-16 Internationalization Engine for WMSSTV
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#include "i18n.h"
#include "ini_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define I18N_MAX_CATALOG_BYTES 65536U

static const char *const g_str_keys[STR_WMSSTV_COUNT] = {
#define WMSSTV_STR(id, key, defw) key,
#include "i18n_keys.h"
#undef WMSSTV_STR
};

static const wchar_t *const g_str_defaults[STR_WMSSTV_COUNT] = {
#define WMSSTV_STR(id, key, defw) defw,
#include "i18n_keys.h"
#undef WMSSTV_STR
};

static HINSTANCE          g_hinst = NULL;
static wmsstv_lang_info_t g_langs[WMSSTV_I18N_MAX_LANGS];
static int                g_lang_count = 0;
static int                g_active_idx = -1;
static int                g_auto_mode = 1;
static wchar_t           *g_strings[STR_WMSSTV_COUNT];

typedef LANGID (WINAPI *i18n_get_langid_fn)(void);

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

static char *trim_ascii(char *s)
{
	size_t n;
	while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
	n = strlen(s);
	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n'))
		s[--n] = '\0';
	return s;
}

/* Pure-C UTF-8 to UTF-16 decoder (zero dependency on WinCE CP_UTF8 tables).
 * Also expands \n -> \r\n, \t -> \t, \\ -> \ when unescape != 0. */
static wchar_t *utf8_to_wide_alloc(const char *src, int unescape)
{
	size_t slen = strlen(src), cap = slen * 2U + 4U, out_n = 0;
	wchar_t *dst = (wchar_t *)malloc(cap * sizeof(wchar_t));
	const unsigned char *p = (const unsigned char *)src;
	if (!dst) return NULL;
	while (*p && out_n + 2U < cap) {
		uint32_t cp = 0;
		if (unescape && p[0] == '\\' && p[1] != '\0') {
			if (p[1] == 'n') { dst[out_n++] = L'\r'; dst[out_n++] = L'\n'; p += 2; continue; }
			if (p[1] == 't') { dst[out_n++] = L'\t'; p += 2; continue; }
			if (p[1] == '\\') { dst[out_n++] = L'\\'; p += 2; continue; }
		}
		if (p[0] < 0x80U) {
			cp = p[0]; p += 1;
		} else if ((p[0] & 0xE0U) == 0xC0U && (p[1] & 0xC0U) == 0x80U) {
			cp = ((uint32_t)(p[0] & 0x1FU) << 6) | (uint32_t)(p[1] & 0x3FU); p += 2;
		} else if ((p[0] & 0xF0U) == 0xE0U && (p[1] & 0xC0U) == 0x80U && (p[2] & 0xC0U) == 0x80U) {
			cp = ((uint32_t)(p[0] & 0x0FU) << 12) | ((uint32_t)(p[1] & 0x3FU) << 6) | (uint32_t)(p[2] & 0x3FU);
			p += 3;
		} else if ((p[0] & 0xF8U) == 0xF0U && (p[1] & 0xC0U) == 0x80U &&
		           (p[2] & 0xC0U) == 0x80U && (p[3] & 0xC0U) == 0x80U) {
			cp = ((uint32_t)(p[0] & 0x07U) << 18) | ((uint32_t)(p[1] & 0x3FU) << 12) |
			     ((uint32_t)(p[2] & 0x3FU) << 6) | (uint32_t)(p[3] & 0x3FU);
			p += 4;
		} else {
			cp = 0xFFFD; p += 1;
		}
		if (cp <= 0xFFFFU) {
			dst[out_n++] = (wchar_t)cp;
		} else if (cp <= 0x10FFFFU) {
			cp -= 0x10000U;
			dst[out_n++] = (wchar_t)(0xD800U + (cp >> 10));
			dst[out_n++] = (wchar_t)(0xDC00U + (cp & 0x3FFU));
		}
	}
	dst[out_n] = L'\0';
	return dst;
}

static int find_key_index(const char *key)
{
	int i;
	for (i = 0; i < (int)STR_WMSSTV_COUNT; ++i) {
		if (strcmp(g_str_keys[i], key) == 0) return i;
	}
	return -1;
}

static char *read_rcdata_bytes(HINSTANCE hInst, uint32_t res_id)
{
	HRSRC hr;
	HGLOBAL hg;
	const void *ptr;
	DWORD sz;
	char *buf;
	if (!hInst || res_id == 0U) return NULL;
	hr = FindResourceW(hInst, MAKEINTRESOURCEW(res_id), MAKEINTRESOURCEW(10));
	if (!hr) return NULL;
	sz = SizeofResource(hInst, hr);
	if (sz == 0 || sz > I18N_MAX_CATALOG_BYTES) return NULL;
	hg = LoadResource(hInst, hr);
	ptr = hg ? LockResource(hg) : NULL;
	if (!ptr) return NULL;
	buf = (char *)malloc((size_t)sz + 1U);
	if (!buf) return NULL;
	memcpy(buf, ptr, (size_t)sz);
	buf[sz] = '\0';
	return buf;
}

static char *read_file_bytes_w(const wchar_t *path)
{
	HANDLE hf;
	DWORD sz, got = 0;
	char *buf;
	if (!path || !path[0]) return NULL;
	hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hf == INVALID_HANDLE_VALUE) return NULL;
	sz = GetFileSize(hf, NULL);
	if (sz == INVALID_FILE_SIZE || sz == 0 || sz > I18N_MAX_CATALOG_BYTES) { CloseHandle(hf); return NULL; }
	buf = (char *)malloc((size_t)sz + 1U);
	if (!buf) { CloseHandle(hf); return NULL; }
	if (!ReadFile(hf, buf, sz, &got, NULL)) got = 0;
	CloseHandle(hf);
	buf[got] = '\0';
	return buf;
}

static void parse_langids(const char *val, wmsstv_lang_info_t *meta)
{
	const char *p = val;
	meta->langid_count = 0;
	while (p && *p && meta->langid_count < WMSSTV_I18N_MAX_LANGIDS) {
		char *endp = NULL;
		unsigned long v = strtoul(p, &endp, 0);
		if (endp == p) break;
		if (v > 0UL && v <= 0xFFFFUL) meta->langids[meta->langid_count++] = (uint16_t)v;
		p = endp;
		while (*p == ',' || *p == ' ' || *p == '\t') ++p;
	}
}

static int parse_catalog_buffer(char *buf, wmsstv_lang_info_t *meta_out,
	wchar_t **table_out, int *matched_out)
{
	char *p = buf, sec[24];
	int matched = 0;
	if (!buf) return 0;
	if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
	sec[0] = '\0';
	while (*p) {
		char *eol = p, *line, *eq;
		while (*eol && *eol != '\n' && *eol != '\r') ++eol;
		if (*eol) { *eol = '\0'; ++eol; while (*eol == '\n' || *eol == '\r') ++eol; }
		line = trim_ascii(p);
		if (line[0] == '[' && line[strlen(line) - 1] == ']') {
			size_t slen = strlen(line) - 2U;
			if (slen >= sizeof(sec)) slen = sizeof(sec) - 1U;
			memcpy(sec, line + 1, slen); sec[slen] = '\0';
		} else if (line[0] != '\0' && line[0] != ';' && line[0] != '#') {
			eq = strchr(line, '=');
			if (eq) {
				char *k, *v;
				*eq = '\0';
				k = trim_ascii(line);
				v = eq + 1;
				while (*v == ' ' || *v == '\t') ++v;
				if (ascii_icmp(sec, "meta") == 0 && meta_out) {
					v = trim_ascii(v);
					if (ascii_icmp(k, "code") == 0) {
						strncpy(meta_out->code, v, sizeof(meta_out->code) - 1);
						meta_out->code[sizeof(meta_out->code) - 1] = '\0';
					} else if (ascii_icmp(k, "name") == 0) {
						wchar_t *wn = utf8_to_wide_alloc(v, 0);
						if (wn) {
							wcsncpy(meta_out->native_name, wn, 47);
							meta_out->native_name[47] = L'\0';
							free(wn);
						}
					} else if (ascii_icmp(k, "english_name") == 0) {
						strncpy(meta_out->english_name, v, sizeof(meta_out->english_name) - 1);
						meta_out->english_name[sizeof(meta_out->english_name) - 1] = '\0';
					} else if (ascii_icmp(k, "langids") == 0 || ascii_icmp(k, "langid") == 0) {
						parse_langids(v, meta_out);
					} else if (ascii_icmp(k, "primary_langid") == 0) {
						meta_out->primary_langid = (uint16_t)strtoul(v, NULL, 0);
					}
				} else if (ascii_icmp(sec, "strings") == 0) {
					int idx = find_key_index(k);
					if (idx >= 0) {
						++matched;
						if (table_out) {
							wchar_t *wv = utf8_to_wide_alloc(v, 1);
							if (wv) {
								if (table_out[idx]) free(table_out[idx]);
								table_out[idx] = wv;
							}
						}
					}
				}
			}
		}
		p = eol;
	}
	if (matched_out) *matched_out = matched;
	return 1;
}

static void clear_loaded_strings(void)
{
	int i;
	for (i = 0; i < (int)STR_WMSSTV_COUNT; ++i) {
		if (g_strings[i]) { free(g_strings[i]); g_strings[i] = NULL; }
	}
}

static int find_lang_by_code(const char *code)
{
	int i;
	if (!code || !code[0]) return -1;
	for (i = 0; i < g_lang_count; ++i) {
		if (ascii_icmp(g_langs[i].code, code) == 0) return i;
	}
	return -1;
}

static void register_catalog_entry(const wmsstv_lang_info_t *info)
{
	int idx;
	if (!info || !info->code[0]) return;
	idx = find_lang_by_code(info->code);
	if (idx >= 0) {
		/* External file overrides built-in catalog of the same code */
		uint32_t prev_rc = g_langs[idx].rcdata_id;
		g_langs[idx] = *info;
		if (g_langs[idx].rcdata_id == 0U) g_langs[idx].rcdata_id = prev_rc;
		return;
	}
	if (g_lang_count < WMSSTV_I18N_MAX_LANGS) {
		g_langs[g_lang_count++] = *info;
	}
}

static void register_builtin_rcdata(uint32_t res_id, const char *fallback_code, const wchar_t *fallback_name)
{
	wmsstv_lang_info_t info;
	char *buf;
	memset(&info, 0, sizeof(info));
	info.rcdata_id = res_id;
	buf = read_rcdata_bytes(g_hinst, res_id);
	if (buf) {
		parse_catalog_buffer(buf, &info, NULL, NULL);
		free(buf);
	}
	if (!info.code[0] && fallback_code) {
		strncpy(info.code, fallback_code, sizeof(info.code) - 1);
		wcsncpy(info.native_name, fallback_name ? fallback_name : L"English", 47);
	}
	register_catalog_entry(&info);
}

static uint16_t call_langid_proc(HMODULE mod, const char *name_a, const wchar_t *name_w)
{
	i18n_get_langid_fn fn = NULL;
	if (!mod) return 0;
#ifdef _WIN32_WCE
	(void)name_a;
	fn = (i18n_get_langid_fn)GetProcAddressW(mod, name_w);
#else
	(void)name_w;
	fn = (i18n_get_langid_fn)GetProcAddress(mod, name_a);
#endif
	return fn ? (uint16_t)fn() : 0U;
}

extern "C" uint16_t wmsstv_i18n_detect_system_langid(void)
{
#ifdef _WIN32_WCE
	HMODULE mod = GetModuleHandleW(L"coredll.dll");
#else
	HMODULE mod = GetModuleHandleW(L"kernel32.dll");
#endif
	uint16_t lid = call_langid_proc(mod, "GetUserDefaultUILanguage", L"GetUserDefaultUILanguage");
	if (lid) return lid;
	lid = call_langid_proc(mod, "GetSystemDefaultUILanguage", L"GetSystemDefaultUILanguage");
	if (lid) return lid;
	lid = call_langid_proc(mod, "GetUserDefaultLangID", L"GetUserDefaultLangID");
	if (lid) return lid;
	return call_langid_proc(mod, "GetSystemDefaultLangID", L"GetSystemDefaultLangID");
}

extern "C" int wmsstv_i18n_match_langid(uint16_t langid)
{
	int i, k, en_idx = find_lang_by_code("en-US");
	uint16_t primary = (uint16_t)PRIMARYLANGID(langid);
	if (langid != 0U) {
		for (i = 0; i < g_lang_count; ++i) {
			for (k = 0; k < g_langs[i].langid_count; ++k) {
				if (g_langs[i].langids[k] == langid) return i;
			}
		}
		for (i = 0; i < g_lang_count; ++i) {
			if (g_langs[i].primary_langid != 0U && g_langs[i].primary_langid == primary) return i;
		}
	}
	return (en_idx >= 0) ? en_idx : 0;
}

static void apply_catalog_index(int idx)
{
	int en_idx = find_lang_by_code("en-US");
	char *buf;
	clear_loaded_strings();
	if (en_idx >= 0 && en_idx != idx) {
		buf = g_langs[en_idx].is_external
			? read_file_bytes_w(g_langs[en_idx].file_path)
			: read_rcdata_bytes(g_hinst, g_langs[en_idx].rcdata_id);
		if (buf) { parse_catalog_buffer(buf, NULL, g_strings, NULL); free(buf); }
	}
	if (idx >= 0 && idx < g_lang_count) {
		buf = g_langs[idx].is_external
			? read_file_bytes_w(g_langs[idx].file_path)
			: read_rcdata_bytes(g_hinst, g_langs[idx].rcdata_id);
		if (buf) { parse_catalog_buffer(buf, NULL, g_strings, NULL); free(buf); }
		g_active_idx = idx;
	} else {
		g_active_idx = (en_idx >= 0) ? en_idx : 0;
	}
}

extern "C" int wmsstv_i18n_scan_dir_w(const wchar_t *dir_path)
{
	wchar_t pattern[MAX_PATH];
	WIN32_FIND_DATAW fd;
	HANDLE hf;
	int found = 0;
	if (!dir_path || !dir_path[0] || wcslen(dir_path) + 10U >= MAX_PATH) return 0;
	_snwprintf(pattern, MAX_PATH - 1, L"%s\\*.lang", dir_path);
	pattern[MAX_PATH - 1] = L'\0';
	hf = FindFirstFileW(pattern, &fd);
	if (hf == INVALID_HANDLE_VALUE) return 0;
	do {
		if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
			wchar_t full[MAX_PATH];
			char *buf;
			if (wcslen(dir_path) + 1U + wcslen(fd.cFileName) < MAX_PATH) {
				_snwprintf(full, MAX_PATH - 1, L"%s\\%s", dir_path, fd.cFileName);
				full[MAX_PATH - 1] = L'\0';
				buf = read_file_bytes_w(full);
				if (buf) {
					wmsstv_lang_info_t info;
					memset(&info, 0, sizeof(info));
					info.is_external = 1;
					wcsncpy(info.file_path, full, MAX_PATH - 1);
					parse_catalog_buffer(buf, &info, NULL, NULL);
					free(buf);
					if (info.code[0]) { register_catalog_entry(&info); ++found; }
				}
			}
		}
	} while (FindNextFileW(hf, &fd));
	FindClose(hf);
	return found;
}

extern "C" int wmsstv_i18n_init(HINSTANCE hInst, const char *cli_override_or_null)
{
	wchar_t exe_dir[MAX_PATH], *slash;
	wmsstv_app_config_t cfg;
	DWORD len;
	const char *wanted = "auto";

	wmsstv_i18n_shutdown();
	g_hinst = hInst;
	g_lang_count = 0;
	g_active_idx = -1;
	g_auto_mode = 1;

	/* Register built-in embedded languages (zero external file dependency). */
	register_builtin_rcdata(WMSSTV_RCDATA_LANG_EN_US, "en-US", L"English (US)");
	register_builtin_rcdata(WMSSTV_RCDATA_LANG_ZH_CN, "zh-CN", L"\x7B80\x4F53\x4E2D\x6587");

	/* Discover optional drop-in catalogs under <exe_dir>\lang\*.lang (no CWD). */
	len = GetModuleFileNameW(NULL, exe_dir, MAX_PATH - 16);
	if (len > 0 && len < MAX_PATH - 16) {
		slash = wcsrchr(exe_dir, L'\\');
		if (slash) {
			wcscpy(slash + 1, L"lang");
			wmsstv_i18n_scan_dir_w(exe_dir);
		}
	}

	wmsstv_config_load_w(&cfg, NULL);
	if (cli_override_or_null && cli_override_or_null[0]) wanted = cli_override_or_null;
	else if (cfg.language[0]) wanted = cfg.language;
	return wmsstv_i18n_select(wanted, 0);
}

extern "C" void wmsstv_i18n_shutdown(void)
{
	clear_loaded_strings();
	g_lang_count = 0;
	g_active_idx = -1;
	g_auto_mode = 1;
}

extern "C" int wmsstv_i18n_select(const char *code_or_auto, int save_to_ini)
{
	int idx;
	if (!code_or_auto || !code_or_auto[0] || ascii_icmp(code_or_auto, "auto") == 0) {
		g_auto_mode = 1;
		idx = wmsstv_i18n_match_langid(wmsstv_i18n_detect_system_langid());
	} else {
		idx = find_lang_by_code(code_or_auto);
		if (idx < 0) return 0;
		g_auto_mode = 0;
	}
	apply_catalog_index(idx);
	if (save_to_ini) {
		wmsstv_app_config_t cfg;
		wmsstv_config_load_w(&cfg, NULL);
		strncpy(cfg.language, g_auto_mode ? "auto" : g_langs[g_active_idx].code, WMSSTV_INI_LANG_MAX - 1);
		cfg.language[WMSSTV_INI_LANG_MAX - 1] = '\0';
		wmsstv_config_save_w(&cfg, NULL);
	}
	return 1;
}

extern "C" const wchar_t *wmsstv_tr(wmsstv_str_id_t id)
{
	if (id < 0 || id >= STR_WMSSTV_COUNT) return L"";
	return g_strings[id] ? g_strings[id] : g_str_defaults[id];
}

extern "C" const char *wmsstv_tr_key_name(wmsstv_str_id_t id)
{
	if (id < 0 || id >= STR_WMSSTV_COUNT) return "";
	return g_str_keys[id];
}

extern "C" int wmsstv_i18n_get_count(void) { return g_lang_count; }

extern "C" const wmsstv_lang_info_t *wmsstv_i18n_get_info(int index)
{
	if (index < 0 || index >= g_lang_count) return NULL;
	return &g_langs[index];
}

extern "C" int wmsstv_i18n_is_auto(void) { return g_auto_mode; }

extern "C" const char *wmsstv_i18n_current_code(void)
{
	if (g_active_idx >= 0 && g_active_idx < g_lang_count) return g_langs[g_active_idx].code;
	return "en-US";
}

extern "C" const wchar_t *wmsstv_i18n_current_name_w(void)
{
	if (g_active_idx >= 0 && g_active_idx < g_lang_count && g_langs[g_active_idx].native_name[0])
		return g_langs[g_active_idx].native_name;
	return L"English (US)";
}

extern "C" int wmsstv_i18n_validate_file_w(const wchar_t *path, int *out_matched_keys, int *out_missing_keys)
{
	wchar_t **tmp;
	char *buf = read_file_bytes_w(path);
	int matched = 0, missing = 0, i;
	if (!buf) return 0;
	tmp = (wchar_t **)calloc((size_t)STR_WMSSTV_COUNT, sizeof(wchar_t *));
	if (!tmp) { free(buf); return 0; }
	parse_catalog_buffer(buf, NULL, tmp, &matched);
	free(buf);
	for (i = 0; i < (int)STR_WMSSTV_COUNT; ++i) {
		if (!tmp[i]) ++missing;
		else free(tmp[i]);
	}
	free(tmp);
	if (out_matched_keys) *out_matched_keys = matched;
	if (out_missing_keys) *out_missing_keys = missing;
	return 1;
}
