/*
 * ini_config.h -- Zero-dependency portable INI persistence (<exe_dir>\wmsstv.ini)
 *
 * Works identically on WinCE 5.0 (where coredll.dll lacks GetPrivateProfileString
 * and cold reboot wipes registry), WM 5/6, and Win32 desktop.
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_INI_CONFIG_H
#define WMSSTV_INI_CONFIG_H

#include "compat_types.h"

WMSSTV_EXTERN_C_BEGIN

#define WMSSTV_INI_TEXT_MAX 48
#define WMSSTV_INI_LANG_MAX 16

typedef struct wmsstv_app_config_t {
	/* [General] */
	int  default_workspace_sstv; /* 1=SSTV, 0=DIGI */
	int  keep_backlight;         /* 0/1 */
	int  auto_save_rx;           /* 0/1 */
	char language[WMSSTV_INI_LANG_MAX]; /* "auto", "en-US", "zh-CN", or external code */

	/* [SSTV] */
	int     default_mode;        /* -1=Auto VIS, 0..9=mode_id */
	int32_t sample_rate;         /* default 11025 */
	int32_t manual_slant_ppm;    /* default 0 */
	int32_t manual_freq_offset_hz; /* default 0 */
	char    callsign[WMSSTV_INI_TEXT_MAX];
	char    subtitle[WMSSTV_INI_TEXT_MAX];
	int     overlay_enabled;     /* 0/1 */
	int     image_fit_mode;      /* 0=letterbox, 1=crop (default), 2=stretch */

	/* [DSP] */
	int     preferred_backend;   /* 0=AUTO,1=FIXED,2=ARMV5TE,3=VFPV2,4=ARMV7,5=X86_FP,6=ARMV6 */
} wmsstv_app_config_t;

/* Populate factory defaults. */
void wmsstv_config_defaults(wmsstv_app_config_t *cfg);

/* Build `<exe_dir>\wmsstv.ini` path. Returns 1 on success. */
int  wmsstv_config_default_path_w(wchar_t *out_path, size_t max_chars);

/* Load config from `path_or_null` (NULL -> `<exe_dir>\wmsstv.ini`).
 * Always starts from defaults so missing file/keys fall back cleanly.
 * Returns 1 if file existed and was parsed, 0 if defaults were used. */
int  wmsstv_config_load_w(wmsstv_app_config_t *cfg, const wchar_t *path_or_null);

/* Save config to `path_or_null` (NULL -> `<exe_dir>\wmsstv.ini`). Returns 1 on success. */
int  wmsstv_config_save_w(const wmsstv_app_config_t *cfg, const wchar_t *path_or_null);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_INI_CONFIG_H */
