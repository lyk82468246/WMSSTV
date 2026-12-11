/*
 * i18n.h -- Extensible UTF-8/UTF-16 Internationalization Engine for WMSSTV
 *
 * Architecture (inspired by Positron's dynamic WM/CE locale detection, extended
 * for drop-in multi-language scalability):
 *   - Built-in languages (en-US, zh-CN) are embedded as raw UTF-8 RCDATA inside
 *     WMSSTV.exe so the standalone binary needs zero external files.
 *   - External drop-in catalogs placed in <exe_dir>\lang\*.lang are discovered
 *     automatically at startup (can add new languages or override built-ins).
 *   - Missing keys in any language gracefully fall back to en-US, then compiled
 *     English literals, guaranteeing non-NULL, non-empty UI text.
 *   - Runtime language switching updates all menus/views without restarting.
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_I18N_H
#define WMSSTV_I18N_H

#include "compat_types.h"
#include <windows.h>

WMSSTV_EXTERN_C_BEGIN

/* Embedded RCDATA resource IDs (must match src/ui/resource.h) */
#define WMSSTV_RCDATA_LANG_EN_US  210
#define WMSSTV_RCDATA_LANG_ZH_CN  211

/* Dynamic menu command ID range for Tools -> Language submenu */
#define ID_LANG_AUTO              34100
#define ID_LANG_FIRST             34101
#define WMSSTV_I18N_MAX_LANGS     16
#define WMSSTV_I18N_MAX_LANGIDS   8

typedef enum wmsstv_str_id_t {
#define WMSSTV_STR(id, key, defw) id,
#include "i18n_keys.h"
#undef WMSSTV_STR
	STR_WMSSTV_COUNT
} wmsstv_str_id_t;

typedef struct wmsstv_lang_info_t {
	char     code[16];            /* BCP-47 tag, e.g. "en-US", "zh-CN", "ja-JP" */
	wchar_t  native_name[48];     /* Display name in native script, e.g. L"简体中文" */
	char     english_name[48];    /* ASCII name for logs/diagnostics */
	uint16_t langids[WMSSTV_I18N_MAX_LANGIDS];
	int      langid_count;
	uint16_t primary_langid;      /* e.g. LANG_CHINESE (0x04), LANG_ENGLISH (0x09) */
	uint32_t rcdata_id;           /* >0 if embedded RCDATA, 0 if external-only */
	int      is_external;         /* 1 if backed by <exe_dir>\lang\*.lang */
	wchar_t  file_path[MAX_PATH]; /* Full path when is_external == 1 */
} wmsstv_lang_info_t;

/* Initialize catalog registry (built-in RCDATA + <exe_dir>\lang\*.lang) and load
 * language from wmsstv.ini (or optional cli_override_or_null, e.g. "zh-CN"). */
int  wmsstv_i18n_init(HINSTANCE hInst, const char *cli_override_or_null);
void wmsstv_i18n_shutdown(void);

/* Fast O(1) lookup returning cached UTF-16 string (always non-NULL). */
const wchar_t *wmsstv_tr(wmsstv_str_id_t id);
const char    *wmsstv_tr_key_name(wmsstv_str_id_t id);

/* Enumerate discovered languages (built-in + external). */
int                       wmsstv_i18n_get_count(void);
const wmsstv_lang_info_t *wmsstv_i18n_get_info(int index);

/* Current selection state and live switching. */
int         wmsstv_i18n_is_auto(void);
const char *wmsstv_i18n_current_code(void);
const wchar_t *wmsstv_i18n_current_name_w(void);
uint16_t    wmsstv_i18n_detect_system_langid(void);
int         wmsstv_i18n_match_langid(uint16_t langid);
int         wmsstv_i18n_select(const char *code_or_auto, int save_to_ini);

/* Host/unit-test helpers: parse an external UTF-8 .lang file directly into a
 * string table or register external files from a specific directory. */
int  wmsstv_i18n_scan_dir_w(const wchar_t *dir_path);
int  wmsstv_i18n_validate_file_w(const wchar_t *path, int *out_matched_keys, int *out_missing_keys);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_I18N_H */
