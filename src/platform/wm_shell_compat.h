/*
 * wm_shell_compat.h -- Dynamic LoadLibrary("aygshell.dll") compatibility layer
 *
 * Avoids any static dependency on aygshell.lib so one ARMV4I binary runs across
 * Windows CE 5.0 (no aygshell), Windows Mobile 5.0, and Windows Mobile 6.x,
 * while compiling cleanly on Win32 desktop as safe no-op stubs.
 *
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_WM_SHELL_COMPAT_H
#define WMSSTV_WM_SHELL_COMPAT_H

#include "../common/compat_types.h"
#include <windows.h>

#if WMSSTV_PLATFORM_WINCE
/*
 * WM6 SDK <aygshell.h> provides struct/flag definitions only and does NOT emit
 * #pragma comment(lib, "aygshell.lib"). All runtime calls MUST go through the
 * wmsstv_sh_* wrappers below.
 */
#include <aygshell.h>
#endif

WMSSTV_EXTERN_C_BEGIN

/* Returns non-zero if aygshell.dll was dynamically loaded at runtime. */
BOOL  wmsstv_sh_is_aygshell_available(void);

/* Force pure CE5 shell degradation (pretend aygshell.dll is absent; for testing/CE5). */
void  wmsstv_sh_set_force_ce5(int force);
int   wmsstv_sh_is_force_ce5(void);

/* Releases cached aygshell.dll module handle on shutdown (optional). */
void  wmsstv_sh_shutdown(void);

/* Cross-platform soft-keyboard (SIP) hint: show=1 raises SIP, show=0 lowers SIP.
 * Safe no-op on pure CE5 and Win32 desktop. */
BOOL  wmsstv_sh_sip_show(HWND hwnd, int show);

#if WMSSTV_PLATFORM_WINCE

BOOL  wmsstv_sh_create_menubar(SHMENUBARINFO *pmbi);
BOOL  wmsstv_sh_init_dialog(SHINITDLGINFO *pshidi);
BOOL  wmsstv_sh_handle_wm_activate(HWND hwnd, WPARAM wParam, LPARAM lParam,
                                   SHACTIVATEINFO *psai, DWORD dwFlags);
BOOL  wmsstv_sh_handle_wm_setting_change(HWND hwnd, WPARAM wParam, LPARAM lParam,
                                         SHACTIVATEINFO *psai);
BOOL  wmsstv_sh_sip_info(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni);
DWORD wmsstv_sh_recognize_gesture(SHRGINFO *shrg);

#endif /* WMSSTV_PLATFORM_WINCE */

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_WM_SHELL_COMPAT_H */
