/*
 * diag_log.h -- Bounded 128 KiB field diagnostic logger (Positron-style)
 *
 * Active automatically in _DEBUG builds, or on-demand in Release builds via
 * --diag-log. Zero disk I/O overhead when disabled.
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_DIAG_LOG_H
#define WMSSTV_DIAG_LOG_H

#include "compat_types.h"

WMSSTV_EXTERN_C_BEGIN

#define WMSSTV_DIAG_MAX_BYTES (128U * 1024U)

/* Begin a bounded logging session.
 * If force_enable == 0, only enables in _DEBUG builds.
 * If path_or_null == NULL, uses \Temp\wmsstv-debug.log (WinCE) or %TEMP%\wmsstv-debug.log (Win32). */
void wmsstv_diag_begin_w(const wchar_t *path_or_null, int force_enable);
void wmsstv_diag_end(void);
int  wmsstv_diag_is_enabled(void);
uint32_t wmsstv_diag_bytes_written(void);

/* Append one timestamped diagnostic line (capped & thread-safe). */
void wmsstv_diag_logf(const char *tag, const char *fmt, ...);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_DIAG_LOG_H */
