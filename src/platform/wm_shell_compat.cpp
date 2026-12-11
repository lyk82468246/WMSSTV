/*
 * wm_shell_compat.cpp -- Dynamic LoadLibrary("aygshell.dll") compatibility layer
 *
 * Part of WMSSTV (GPLv2).
 */

#include "wm_shell_compat.h"

static int g_force_ce5_shell = 0;

extern "C" void wmsstv_sh_set_force_ce5(int force)
{
	g_force_ce5_shell = force ? 1 : 0;
	if (g_force_ce5_shell) {
		wmsstv_sh_shutdown();
	}
}

extern "C" int wmsstv_sh_is_force_ce5(void)
{
	return g_force_ce5_shell;
}

#if WMSSTV_PLATFORM_WINCE

typedef BOOL  (WINAPI *pfn_SHCreateMenuBar_t)(SHMENUBARINFO *);
typedef BOOL  (WINAPI *pfn_SHInitDialog_t)(PSHINITDLGINFO);
typedef BOOL  (WINAPI *pfn_SHHandleWMActivate_t)(HWND, WPARAM, LPARAM, SHACTIVATEINFO *, DWORD);
typedef BOOL  (WINAPI *pfn_SHHandleWMSettingChange_t)(HWND, WPARAM, LPARAM, SHACTIVATEINFO *);
typedef BOOL  (WINAPI *pfn_SHSipInfo_t)(UINT, UINT, PVOID, UINT);
typedef BOOL  (WINAPI *pfn_SHSipPreference_t)(HWND, SIPSTATE);
typedef DWORD (WINAPI *pfn_SHRecognizeGesture_t)(SHRGINFO *);

/* Documented WM5/WM6 aygshell.dll ABI ordinals (fallback if export names stripped). */
#define WMSSTV_ORD_SHSipInfo               4
#define WMSSTV_ORD_SHCreateMenuBar        34
#define WMSSTV_ORD_SHRecognizeGesture     40
#define WMSSTV_ORD_SHInitDialog           56
#define WMSSTV_ORD_SHHandleWMSettingChange 83
#define WMSSTV_ORD_SHHandleWMActivate     84

struct wm_shell_state_t {
	int                          initialized;
	HMODULE                      hModule;
	pfn_SHCreateMenuBar_t        pSHCreateMenuBar;
	pfn_SHInitDialog_t           pSHInitDialog;
	pfn_SHHandleWMActivate_t     pSHHandleWMActivate;
	pfn_SHHandleWMSettingChange_t pSHHandleWMSettingChange;
	pfn_SHSipInfo_t              pSHSipInfo;
	pfn_SHSipPreference_t        pSHSipPreference;
	pfn_SHRecognizeGesture_t     pSHRecognizeGesture;
};

static struct wm_shell_state_t g_shell = { 0 };

static FARPROC resolve_aygshell_proc(HMODULE hMod, LPCWSTR name, WORD ordinal)
{
	FARPROC p = NULL;
	if (hMod == NULL) {
		return NULL;
	}
	p = GetProcAddress(hMod, name);
	if (p == NULL && ordinal != 0) {
		p = GetProcAddress(hMod, (LPCWSTR)MAKEINTRESOURCEW(ordinal));
	}
	return p;
}

static void ensure_shell_loaded(void)
{
	if (g_shell.initialized) {
		return;
	}
	g_shell.initialized = 1;
	if (g_force_ce5_shell) {
		return;
	}
	g_shell.hModule = LoadLibraryW(L"aygshell.dll");
	if (g_shell.hModule == NULL) {
		return;
	}

	g_shell.pSHCreateMenuBar = (pfn_SHCreateMenuBar_t)resolve_aygshell_proc(
		g_shell.hModule, L"SHCreateMenuBar", WMSSTV_ORD_SHCreateMenuBar);
	g_shell.pSHInitDialog = (pfn_SHInitDialog_t)resolve_aygshell_proc(
		g_shell.hModule, L"SHInitDialog", WMSSTV_ORD_SHInitDialog);
	g_shell.pSHHandleWMActivate = (pfn_SHHandleWMActivate_t)resolve_aygshell_proc(
		g_shell.hModule, L"SHHandleWMActivate", WMSSTV_ORD_SHHandleWMActivate);
	g_shell.pSHHandleWMSettingChange = (pfn_SHHandleWMSettingChange_t)resolve_aygshell_proc(
		g_shell.hModule, L"SHHandleWMSettingChange", WMSSTV_ORD_SHHandleWMSettingChange);
	g_shell.pSHSipInfo = (pfn_SHSipInfo_t)resolve_aygshell_proc(
		g_shell.hModule, L"SHSipInfo", WMSSTV_ORD_SHSipInfo);
	g_shell.pSHSipPreference = (pfn_SHSipPreference_t)resolve_aygshell_proc(
		g_shell.hModule, L"SHSipPreference", 0);
	g_shell.pSHRecognizeGesture = (pfn_SHRecognizeGesture_t)resolve_aygshell_proc(
		g_shell.hModule, L"SHRecognizeGesture", WMSSTV_ORD_SHRecognizeGesture);
}

extern "C" BOOL wmsstv_sh_is_aygshell_available(void)
{
	ensure_shell_loaded();
	return (g_shell.hModule != NULL) ? TRUE : FALSE;
}

extern "C" void wmsstv_sh_shutdown(void)
{
	if (g_shell.hModule != NULL) {
		FreeLibrary(g_shell.hModule);
	}
	g_shell.initialized = 0;
	g_shell.hModule = NULL;
	g_shell.pSHCreateMenuBar = NULL;
	g_shell.pSHInitDialog = NULL;
	g_shell.pSHHandleWMActivate = NULL;
	g_shell.pSHHandleWMSettingChange = NULL;
	g_shell.pSHSipInfo = NULL;
	g_shell.pSHSipPreference = NULL;
	g_shell.pSHRecognizeGesture = NULL;
}

extern "C" BOOL wmsstv_sh_create_menubar(SHMENUBARINFO *pmbi)
{
	ensure_shell_loaded();
	if (g_shell.pSHCreateMenuBar != NULL && pmbi != NULL) {
		return g_shell.pSHCreateMenuBar(pmbi);
	}
	if (pmbi != NULL) {
		pmbi->hwndMB = NULL;
	}
	return FALSE;
}

extern "C" BOOL wmsstv_sh_init_dialog(SHINITDLGINFO *pshidi)
{
	ensure_shell_loaded();
	if (g_shell.pSHInitDialog != NULL && pshidi != NULL) {
		return g_shell.pSHInitDialog(pshidi);
	}
	return FALSE;
}

extern "C" BOOL wmsstv_sh_handle_wm_activate(HWND hwnd, WPARAM wParam, LPARAM lParam,
                                             SHACTIVATEINFO *psai, DWORD dwFlags)
{
	ensure_shell_loaded();
	if (g_shell.pSHHandleWMActivate != NULL) {
		return g_shell.pSHHandleWMActivate(hwnd, wParam, lParam, psai, dwFlags);
	}
	return FALSE;
}

extern "C" BOOL wmsstv_sh_handle_wm_setting_change(HWND hwnd, WPARAM wParam, LPARAM lParam,
                                                   SHACTIVATEINFO *psai)
{
	ensure_shell_loaded();
	if (g_shell.pSHHandleWMSettingChange != NULL) {
		return g_shell.pSHHandleWMSettingChange(hwnd, wParam, lParam, psai);
	}
	return FALSE;
}

extern "C" BOOL wmsstv_sh_sip_info(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni)
{
	ensure_shell_loaded();
	if (g_shell.pSHSipInfo != NULL) {
		return g_shell.pSHSipInfo(uiAction, uiParam, pvParam, fWinIni);
	}
	/* Safe CE5 fallback: report SIP not visible. */
	if (uiAction == SPI_GETSIPINFO && pvParam != NULL) {
		SIPINFO *pSip = (SIPINFO *)pvParam;
		pSip->fdwFlags = 0;
	}
	return FALSE;
}

extern "C" BOOL wmsstv_sh_sip_show(HWND hwnd, int show)
{
	ensure_shell_loaded();
	if (g_shell.pSHSipPreference != NULL && hwnd != NULL) {
		return g_shell.pSHSipPreference(hwnd, show ? SIP_UP : SIP_DOWN);
	}
	return FALSE;
}

extern "C" DWORD wmsstv_sh_recognize_gesture(SHRGINFO *shrg)
{
	ensure_shell_loaded();
	if (g_shell.pSHRecognizeGesture != NULL && shrg != NULL) {
		return g_shell.pSHRecognizeGesture(shrg);
	}
	return 0;
}

#else /* Win32 desktop */

extern "C" BOOL wmsstv_sh_is_aygshell_available(void)
{
	return FALSE;
}

extern "C" void wmsstv_sh_shutdown(void)
{
}

extern "C" BOOL wmsstv_sh_sip_show(HWND hwnd, int show)
{
	(void)hwnd; (void)show;
	return FALSE;
}

#endif /* WMSSTV_PLATFORM_WINCE */
