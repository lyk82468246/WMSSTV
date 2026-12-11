/*
 * power_lock.cpp -- Cross-platform WinCE / Win32 sleep & backlight wake lock
 *
 * Part of WMSSTV (GPLv2).
 */

#include "power_lock.h"
#include <windows.h>

static int    g_lock_active    = 0;
static int    g_keep_backlight = 0;

#if WMSSTV_PLATFORM_WINCE

#define WMSSTV_CEDEFAULT_D0   0
#define WMSSTV_POWER_NAME     0x00000001UL

typedef HANDLE (WINAPI *pfn_SetPowerRequirement_t)(
	PVOID pvDevice, int DeviceState, ULONG DeviceFlags, PVOID pvSystemState, ULONG StateFlags);
typedef DWORD (WINAPI *pfn_ReleasePowerRequirement_t)(HANDLE hPowerReq);

static HMODULE                       g_coredll     = NULL;
static pfn_SetPowerRequirement_t     g_pfn_set_req = NULL;
static pfn_ReleasePowerRequirement_t g_pfn_rel_req = NULL;
static int                           g_ce_resolved = 0;
static HANDLE                        g_bkl_handle  = NULL;

static void resolve_ce_power_api(void)
{
	if (g_ce_resolved) {
		return;
	}
	g_ce_resolved = 1;
	g_coredll = GetModuleHandleW(L"coredll.dll");
	if (g_coredll == NULL) {
		g_coredll = LoadLibraryW(L"coredll.dll");
	}
	if (g_coredll != NULL) {
		g_pfn_set_req = (pfn_SetPowerRequirement_t)
			GetProcAddressW(g_coredll, L"SetPowerRequirement");
		g_pfn_rel_req = (pfn_ReleasePowerRequirement_t)
			GetProcAddressW(g_coredll, L"ReleasePowerRequirement");
	}
}

extern "C" void wmsstv_power_lock_acquire(int keep_backlight)
{
	resolve_ce_power_api();
	g_lock_active = 1;
	g_keep_backlight = keep_backlight ? 1 : 0;
	SystemIdleTimerReset();

	if (g_keep_backlight && g_bkl_handle == NULL && g_pfn_set_req != NULL) {
		g_bkl_handle = g_pfn_set_req(
			(PVOID)L"BKL1:", WMSSTV_CEDEFAULT_D0, WMSSTV_POWER_NAME, NULL, 0);
	} else if (!g_keep_backlight && g_bkl_handle != NULL && g_pfn_rel_req != NULL) {
		g_pfn_rel_req(g_bkl_handle);
		g_bkl_handle = NULL;
	}
}

extern "C" void wmsstv_power_lock_pulse(void)
{
	if (g_lock_active) {
		SystemIdleTimerReset();
	}
}

extern "C" void wmsstv_power_lock_release(void)
{
	if (g_bkl_handle != NULL && g_pfn_rel_req != NULL) {
		g_pfn_rel_req(g_bkl_handle);
		g_bkl_handle = NULL;
	}
	g_lock_active = 0;
	g_keep_backlight = 0;
}

#else /* Win32 desktop */

extern "C" void wmsstv_power_lock_acquire(int keep_backlight)
{
	EXECUTION_STATE flags = ES_CONTINUOUS | ES_SYSTEM_REQUIRED;
	g_lock_active = 1;
	g_keep_backlight = keep_backlight ? 1 : 0;
	if (g_keep_backlight) {
		flags |= ES_DISPLAY_REQUIRED;
	}
	SetThreadExecutionState(flags);
}

extern "C" void wmsstv_power_lock_pulse(void)
{
	if (g_lock_active) {
		EXECUTION_STATE flags = ES_SYSTEM_REQUIRED;
		if (g_keep_backlight) {
			flags |= ES_DISPLAY_REQUIRED;
		}
		SetThreadExecutionState(flags);
	}
}

extern "C" void wmsstv_power_lock_release(void)
{
	if (g_lock_active) {
		SetThreadExecutionState(ES_CONTINUOUS);
	}
	g_lock_active = 0;
	g_keep_backlight = 0;
}

#endif

extern "C" int wmsstv_power_lock_is_active(void)
{
	return g_lock_active;
}
