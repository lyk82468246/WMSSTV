#include "misc/winsupport.h"
#include "main.h"
#include "about.h"
#include "waterfall.h"
#include "dlggen.h"
#include "misc/int_fft.h"
#include "ColorTable.h"
#include "trx.h"
#include "macro.h"
#include "cat.h"
#include "trxctrl.h"
#include "stninfo.h"
#include "dxinfo.h"
#include "samplerate.h"
#include "devinfo.h"
#include "qsodata.h"
#include "rtty/rtty.h"
#include "sndmodem.h"
#include "waterfall.h"
#include "sliderpopup.h"
#include "resource.h"
#include "common/ini_config.h"
#include "common/i18n.h"
#include "common/diag_log.h"
#include "platform/wm_shell_compat.h"
#include "platform/power_lock.h"
#include "dsp_hal/cpu_probe.h"
#include "dsp_hal/plugin_loader.h"
#include "sstv_view.h"
#include "dsp_dialog.h"

#ifdef _WIN32_WCE
	#include "WinCE-Defines.h"
#else
	#include <Mmsystem.h>
#endif /* _WIN32_WCE */

#include "Version.h"

#define MAX_LOADSTRING 100

#define MENU_HEIGHT 26

#ifdef _WIN32_WCE
#ifdef WIN32_PLATFORM_PSPC
#include "platform/wm_shell_compat.h"
#endif /* WIN32_PLATFORM_PSPC */
#include <Notify.h>
#endif /* _WIN32_WCE */

#ifndef _WIN32_WCE
#include "dbgwaterfall.h"
#endif /* _WIN32_WCE */

#ifndef MIN
#define MIN(a, b) ((a < b) ? (a) : (b))
#endif /* MIN */

// Global Variables:
extern "C" {
HINSTANCE			g_hInst			 = 0;	// The current instance
HWND				s_hWndMain		 = 0;	// Main window
HWND				s_hWndCommandBar = 0;	// The command bar handle
HWND				s_hWndToolbar	 = 0;
TCHAR			   *g_strSoftwareVersion = _T("PocketDigi ") VERSION _T(" by OK1IAK, derived from gMFSK by OH2BNS");
UINT				s_iTXMode		 = 0;
BOOL				s_bEnableMenuUpdate = TRUE;
BOOL				s_bIsSmartPhone	 = FALSE;
DWORD				s_dwTickIdle	 = 0;
};

TCHAR				szTitle[]       = _T("WMSSTV"); // The title bar text
TCHAR				szWindowClass[] = _T("POCKETDIGI"); // The window class name

static wmsstv_sstv_view_t *s_pSstvView = NULL;
static BOOL                s_bSstvWorkspace = TRUE;
static HANDLE              s_hSingleMutex = NULL;
static HMENU               s_hMenuSstv = 0;
static HMENU               s_hMenuLang = 0;
static void                PopulateSstvMenu(HMENU hMenu);
static BOOL                s_bGuiCapture = FALSE;
static wchar_t             s_guiCapWav[MAX_PATH] = { 0 };
static wchar_t             s_guiCapDir[MAX_PATH] = { 0 };
static char                s_cliLang[16] = { 0 };
static int                 s_cliDiagLog = 0;

static void UpdateWindowTitleLocalized()
{
	if (!s_hWndMain) return;
	SetWindowTextW(s_hWndMain, wmsstv_tr(s_bSstvWorkspace ? STR_APP_TITLE_SSTV : STR_APP_TITLE_DIGI));
}

static void PopulateLanguageMenu(HMENU hMenu)
{
	int i, cnt, is_auto;
	const char *cur;
	if (!hMenu) return;
	for (i = 0; i < 32; ++i)
		if (!DeleteMenu(hMenu, 0, MF_BYPOSITION))
			break;
	is_auto = wmsstv_i18n_is_auto();
	cur = wmsstv_i18n_current_code();
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING | (is_auto ? MF_CHECKED : 0),
		ID_LANG_AUTO, wmsstv_tr(STR_LANG_AUTO));
	AppendMenuW(hMenu, MF_ENABLED | MF_SEPARATOR, 0, 0);
	cnt = wmsstv_i18n_get_count();
	for (i = 0; i < cnt && i < WMSSTV_I18N_MAX_LANGS; ++i) {
		const wmsstv_lang_info_t *li = wmsstv_i18n_get_info(i);
		UINT chk = (!is_auto && li && _stricmp(li->code, cur) == 0) ? MF_CHECKED : 0;
		if (li) {
			AppendMenuW(hMenu, MF_ENABLED | MF_STRING | chk, ID_LANG_FIRST + i,
				li->native_name[0] ? li->native_name : L"Unknown");
		}
	}
}

void main_parse_startup_flags(const wchar_t *wcmd)
{
	wchar_t (*args)[MAX_PATH];
	const wchar_t *p = wcmd;
	int argc = 0, i;
	if (!wcmd || !wcmd[0]) return;
	args = (wchar_t (*)[MAX_PATH])calloc(8, sizeof(wchar_t) * MAX_PATH);
	if (!args) return;
	while (*p && argc < 8) {
		int len = 0;
		while (*p == L' ' || *p == L'\t') ++p;
		if (!*p) break;
		if (*p == L'"') {
			++p;
			while (*p && *p != L'"' && len < MAX_PATH - 1) args[argc][len++] = *p++;
			if (*p == L'"') ++p;
		} else {
			while (*p && *p != L' ' && *p != L'\t' && len < MAX_PATH - 1) args[argc][len++] = *p++;
		}
		args[argc][len] = L'\0';
		argc++;
	}
	for (i = 0; i < argc; ++i) {
		if (wcscmp(args[i], L"--force-ce5-shell") == 0) {
			wmsstv_sh_set_force_ce5(1);
		} else if (wcscmp(args[i], L"--diag-log") == 0) {
			s_cliDiagLog = 1;
		} else if (wcscmp(args[i], L"--lang") == 0 && i + 1 < argc) {
			size_t k;
			for (k = 0; k < sizeof(s_cliLang) - 1 && args[i + 1][k]; ++k)
				s_cliLang[k] = (args[i + 1][k] < 128) ? (char)args[i + 1][k] : '\0';
			s_cliLang[k] = '\0';
			++i;
		} else if (wcscmp(args[i], L"--gui-capture") == 0 && i + 2 < argc) {
			wcsncpy(s_guiCapWav, args[i + 1], MAX_PATH - 1);
			wcsncpy(s_guiCapDir, args[i + 2], MAX_PATH - 1);
			s_bGuiCapture = TRUE;
			i += 2;
		}
	}
	free(args);
}

static void sstv_ptt_bridge(void *ud, int ptt_on)
{
	(void)ud;
	trxctrl_ptt(&g_TrxCtrl, ptt_on ? TRUE : FALSE);
}

static void SyncSstvCallsignFromStnInfo()
{
	if (!s_pSstvView || !g_StnInfo.strCall || !g_StnInfo.strCall[0])
		return;
#ifdef UNICODE
	sstv_view_sync_callsign_from_stninfo(s_pSstvView, g_StnInfo.strCall);
#else
	wchar_t wcall[64];
	wcall[0] = L'\0';
	MultiByteToWideChar(CP_ACP, 0, g_StnInfo.strCall, -1, wcall, 64);
	sstv_view_sync_callsign_from_stninfo(s_pSstvView, wcall);
#endif
}

// Foward declarations of functions included in this code module:
ATOM				MyRegisterClass	(HINSTANCE hInstance, LPTSTR szWindowClass);
BOOL				InitInstance	(HINSTANCE, int);
LRESULT CALLBACK	WndProc			(HWND, UINT, WPARAM, LPARAM);

extern "C" {
SndModem			s_SndModem;
Waterfall			s_Waterfall;
DxInfo				s_DxInfo;
}

SliderPopup			s_SliderPopup;
static int			s_nSliderPopupX;
static int			s_nSliderPopupY;
static int			s_nSliderPopupW;
static int			s_nSliderPopupH;

#ifndef _WIN32_WCE
extern "C" {
DbgWaterfall		s_DbgWaterfall;
}
#endif /* _WIN32_WCE */

Trx*				s_aChannels[CHANNELS_MAX];
int					s_iChannelActive	  = -1;
HMENU				s_hMenuTools		  = 0;
HMENU				s_hMenuWaterfall	  = 0;
HMENU				s_hMenuWaterfallZoom  = 0;
HMENU				s_hMenuWaterfallSpeed = 0;
HMENU				s_hMenuWaterfallDirection = 0;
HMENU				s_hMenuChannels		  = 0;
HMENU				s_hMenuModem		  = 0;
HMENU				s_hMenuMacros		  = 0;
HMENU				s_hMenuCAT			  = 0;

#define WM_USER_WAKEUP	(WM_USER + 1)

LRESULT OnCommand(HWND hWnd, WPARAM wParam, LPARAM lParam);


static void DoLayout()
{
	RECT rectWnd, rectWaterfall, rect;
	int  i;
	int  iBottom;

	if (s_hWndMain == 0 || s_Waterfall.hWnd == 0 || s_iChannelActive == -1)
		return;

	GetClientRect(s_hWndMain, &rectWnd);

	s_nSliderPopupX = rectWnd.right * 3 / 4 - 40;
	s_nSliderPopupW = 80;
	if (s_nSliderPopupX > rectWnd.right - s_nSliderPopupW)
		s_nSliderPopupX = rectWnd.right - s_nSliderPopupW;

#ifdef _WIN32_WCE
	if (!wmsstv_sh_is_aygshell_available() && s_hWndCommandBar != 0) {
		rectWnd.top = CommandBar_Height(s_hWndCommandBar);
	} else if (wmsstv_sh_is_aygshell_available() && s_hWndCommandBar != 0) {
		RECT rcWin, rcMB;
		if (GetWindowRect(s_hWndMain, &rcWin) && GetWindowRect(s_hWndCommandBar, &rcMB)) {
			if (rcMB.top > rcWin.top && rcWin.bottom > rcMB.top) {
				int overlap = rcWin.bottom - rcMB.top;
				if (rectWnd.bottom - overlap > rectWnd.top + 80)
					rectWnd.bottom -= overlap;
			}
		}
	}
#else
	{
		RECT rectToolbar;
		GetClientRect(s_hWndToolbar, &rectToolbar);
		rectWnd.top += rectToolbar.bottom + 2;
	}
#endif /* _WIN32_WCE */

	if (s_bSstvWorkspace && s_pSstvView != NULL) {
		ShowWindow(s_Waterfall.hWnd, SW_HIDE);
		for (i = 0; i < CHANNELS_MAX; ++ i)
			if (s_aChannels[i] != 0)
				ShowWindow(s_aChannels[i]->hWnd, SW_HIDE);
		sstv_view_resize(s_pSstvView, rectWnd.left, rectWnd.top,
			rectWnd.right - rectWnd.left, rectWnd.bottom - rectWnd.top);
		sstv_view_show(s_pSstvView, 1);
		return;
	}
	if (s_pSstvView != NULL) {
		sstv_view_show(s_pSstvView, 0);
		ShowWindow(s_Waterfall.hWnd, SW_SHOW);
	}

//#if defined(_WIN32_WCE) && ! defined(WIN32_PLATFORM_PSPC)
#if 0
	// Handheld PC 2002
//	rectWaterfall.left		= (rectWnd.left + rectWnd.right) / 2;
//	rectWaterfall.right		= rectWnd.right;
	rectWaterfall.left		= rectWnd.left;
	rectWaterfall.right		= (rectWnd.left + rectWnd.right) >> 1;
	rectWaterfall.top		= rectWnd.top;
	rectWaterfall.bottom	= rectWnd.bottom;
	// Rest of the screen after waterfall resize
//	rect.left				= rectWnd.left;
//	rect.right				= rectWaterfall.left;
	rect.left				= rectWaterfall.right;
	rect.right				= rectWnd.right;
	rect.top				= rectWnd.top;
#else
	// Pocket PC or desktop
	rectWaterfall.left		= rectWnd.left;
	rectWaterfall.top		= rectWnd.top;
	rectWaterfall.right		= rectWnd.right;
	rectWaterfall.bottom	= rectWaterfall.top + (rectWnd.bottom - rectWaterfall.top) / 3;
	// Rest of the screen after waterfall resize
	rect.left				= rectWnd.left;
	rect.top				= rectWaterfall.bottom;
	rect.right				= rectWnd.right;
#endif
	MoveWindow(s_Waterfall.hWnd, rectWaterfall.left, rectWaterfall.top,
		rectWaterfall.right - rectWaterfall.left, rectWaterfall.bottom - rectWaterfall.top, TRUE);

	s_nSliderPopupY = rectWnd.top + 5;
	s_nSliderPopupH = rectWnd.bottom - rectWnd.top;
	if (s_nSliderPopupH > 220)
		s_nSliderPopupH = 220;

	iBottom     = rectWnd.bottom - 80;
	for (i = 0; i < CHANNELS_MAX; ++ i)
		if (i != s_iChannelActive && s_aChannels[i] != 0) {
			rect.bottom	= rectWnd.bottom;
			if (! trx_layout(s_aChannels[i], LAYOUT_SINGLELINE, &rect) ||
				rect.bottom > iBottom) {
				ShowWindow(s_aChannels[i]->hWnd, SW_HIDE);
				break;
			}
			MoveWindow(s_aChannels[i]->hWnd, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, FALSE);
			ShowWindow(s_aChannels[i]->hWnd, SW_SHOW);
			InvalidateRect(s_aChannels[i]->hWnd, 0, false);
			rect.top = rect.bottom;
		}
	for (; i < CHANNELS_MAX; ++ i)
		if (i != s_iChannelActive && s_aChannels[i] != 0)
			ShowWindow(s_aChannels[i]->hWnd, SW_HIDE);

	rect.bottom	= rectWnd.bottom;
#ifdef _WIN32_WCE
  #ifdef WIN32_PLATFORM_PSPC
	{
		SIPINFO sipinfo;
		sipinfo.cbSize = sizeof(sipinfo);
		wmsstv_sh_sip_info(SPI_GETSIPINFO, 0, &sipinfo, 0);
		trx_layout(s_aChannels[s_iChannelActive], sipinfo.fdwFlags ? LAYOUT_TRX : LAYOUT_RCV, &rect);
	}
  #else /* WIN32_PLATFORM_PSPC */
	trx_layout(s_aChannels[s_iChannelActive], LAYOUT_TRX, &rect);
  #endif /* WIN32_PLATFORM_PSPC */
#else /* _WIN32_WCE */
	trx_layout(s_aChannels[s_iChannelActive], LAYOUT_TRX, &rect);
#endif /* _WIN32_WCE */
	MoveWindow(s_aChannels[s_iChannelActive]->hWnd, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, TRUE);
	ShowWindow(s_aChannels[s_iChannelActive]->hWnd, SW_SHOW);
	InvalidateRect(s_aChannels[s_iChannelActive]->hWnd, 0, true);
}

void StoreExePathToRegistry(const TCHAR *path)
{
	HKEY   hKey          = 0;
	DWORD  dwDisposition = 0;
	DWORD  dwType	     = REG_SZ;
	DWORD  dwSize        = 0;
	TCHAR *pathCopy		 = _tcsdup(path);
	int	   nLen			 = _tcslen(path);
	int	   i				= 0;

	for (i = nLen - 1; i > 0; -- i)
		if (pathCopy[i] == '\\')
			break;

	if (i == 0)
		goto end; // path separator was not found
	
	if (RegCreateKeyEx(HKEY_LOCAL_MACHINE, _T("Software\\OK1IAK\\PocketDigi"), 0, 0,
		REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, 0, &hKey, &dwDisposition) != ERROR_SUCCESS)
		goto end;

	pathCopy[i] = 0;
	RegSetValueEx(hKey, _T("InstallPath"), 0, REG_SZ,
		(LPBYTE)pathCopy, (i + 1) * sizeof(TCHAR));
	RegSetValueEx(hKey, _T("ProgramName"), 0, REG_SZ,
		(LPBYTE)(pathCopy + i + 1), (nLen - i) * sizeof(TCHAR));

	RegCloseKey(hKey);

end:
	free(pathCopy);
}

extern "C" void ShowMessageOverloaded()
{
	if (MessageBox(s_hWndMain,
		_T("PocketDigi is overloaded. Waterfall speed and zoom were reset and secondary channels closed.\r\n")
		_T("Consider using lower waterfall speed and/or resolution and less secondary channels.\r\n"), 
		_T("PocketDigi: Attention - Idle"), MB_YESNOCANCEL | MB_ICONEXCLAMATION) == IDYES) {
		waterfall_set_speed(&s_Waterfall, WATERFALL_SPEED_NORMAL);
		waterfall_set_magnification(&s_Waterfall, WATERFALL_MAG_0, TRUE);
		waterfall_update_menu(&s_Waterfall, s_hMenuWaterfall);
		OnCommand(s_hWndMain, ID_CHANNEL_CLOSE_OTHERS, 0);
	}
}

extern "C" void ResetIdleCounter()
{
/*
	MSG msg;
	if (PeekMessage(&msg, NULL, 0, 0, PM_NOREMOVE))
		s_dwTickIdle = msg.time;
	else
*/
		s_dwTickIdle = GetTickCount();
}

#ifdef _WIN32_WCE
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPTSTR lpCmdLine, int nCmdShow)
#else /* _WIN32_WCE */
int WINAPI SimWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPTSTR lpCmdLine, int nCmdShow)
#endif /* _WIN32_WCE */
{
	TCHAR exepath[MAX_PATH];

#ifdef _WIN32_WCE
	if (lpCmdLine != NULL && lpCmdLine[0] != L'\0') {
		int smoke_rc = 0;
		if (sstv_view_try_cli_smoke(lpCmdLine, &smoke_rc))
			return smoke_rc;
		main_parse_startup_flags(lpCmdLine);
	}
#endif

	GetModuleFileName(0, exepath, MAX_PATH);

	/* Single-instance check: use named mutex + class-only FindWindow (title changes with i18n/workspace). */
	if (!s_bGuiCapture) {
		s_hSingleMutex = CreateMutexW(NULL, FALSE, L"WMSSTV_SingleInstance_v1");
		if (s_hSingleMutex != NULL && GetLastError() == ERROR_ALREADY_EXISTS) {
			s_hWndMain = FindWindow(szWindowClass, NULL);
			if (s_hWndMain != 0) {
				CloseHandle(s_hSingleMutex);
				s_hSingleMutex = NULL;
#ifdef _WIN32_WCE
#ifndef WIN32_PLATFORM_HPCPRO
				if (_tcscmp(lpCmdLine, APP_RUN_AFTER_WAKEUP) == 0) {
					SendMessage(s_hWndMain, WM_USER_WAKEUP, 0, 0);
					return 0;
				}
#endif /* WIN32_PLATFORM_HPCPRO */
#endif /* _WIN32_WCE */
				SetForegroundWindow((HWND)((ULONG)s_hWndMain | 1));
				if (lpCmdLine != 0 && _tcslen(lpCmdLine) != 0) {
					COPYDATASTRUCT cs;
					cs.dwData = 0;
					cs.cbData = (DWORD)(2 + 2 * _tcslen(lpCmdLine));
					cs.lpData = lpCmdLine;
					SendMessage(s_hWndMain, WM_COPYDATA, NULL, (LPARAM)&cs);
				} else {
					SendMessage(s_hWndMain, WM_APP, 0, 0);
				}
				return 0;
			}
		}
	}

	// Perform application initialization:
	if (! InitInstance(hInstance, nCmdShow)) 
		return FALSE;
  
#ifdef _WIN32_WCE
	{ // Main message loop:
		MSG msg;
#ifndef WIN32_PLATFORM_HPCPRO
		CeRunAppAtEvent(exepath, NOTIFICATION_EVENT_WAKEUP);
#endif /* WIN32_PLATFORM_HPCPRO */
		StoreExePathToRegistry(exepath);
#if 0
		ResetIdleCounter();
		for (;;) {
			do {
//				MsgWaitForMultipleObjects
				if (! GetMessage(&msg, NULL, 0, 0))
					goto end;
				if (! sliderpopup_pretranslate_message(&s_SliderPopup, &msg) &&
					! main_pretranslate_message(&msg)) {
					TranslateMessage(&msg);
					DispatchMessage(&msg);
				}
				if (msg.message == WM_LBUTTONDOWN   || msg.message == WM_RBUTTONDOWN ||
					msg.message == WM_LBUTTONDBLCLK || msg.message == WM_RBUTTONDBLCLK ||
					msg.message == WM_MOUSEMOVE     || msg.message == WM_KEYDOWN ||
					msg.message == WM_PAINT)
					s_dwTickIdle = msg.time;
				// PocketDigi did not idle for 10 seconds
				else {
					DWORD diff = msg.time - s_dwTickIdle;
					if (diff > 10000 && diff < 0x7fffffff) {
						if (! PeekMessage(&msg, NULL, WM_EXITMENULOOP, WM_EXITMENULOOP, PM_NOREMOVE))
							ShowMessageOverloaded();
						s_dwTickIdle = msg.time;
					}
				}
			} while (PeekMessage(&msg, NULL, 0, 0, PM_NOREMOVE));
			// do idle processing
			ResetIdleCounter();
		}
#else
		while (GetMessage(&msg, NULL, 0, 0)) {
			if (! sliderpopup_pretranslate_message(&s_SliderPopup, &msg) &&
				! main_pretranslate_message(&msg)) {
				TranslateMessage(&msg);
				DispatchMessage(&msg);
			}
	    }
#endif
end:
#ifndef WIN32_PLATFORM_HPCPRO
		CeRunAppAtEvent(exepath, NOTIFICATION_EVENT_NONE);
#endif /* WIN32_PLATFORM_HPCPRO */
		return msg.wParam;
	}
#else
	StoreExePathToRegistry(exepath);
	return 0;
#endif /* _WIN32_WCE */
}

//
//  FUNCTION: MyRegisterClass()
ATOM MyRegisterClass(HINSTANCE hInstance, LPTSTR szWindowClass)
{
  WNDCLASS	wc;
  
  wc.style			= CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc	= (WNDPROC)WndProc;
  wc.cbClsExtra		= 0;
  wc.cbWndExtra		= 0;
  wc.hInstance		= hInstance;
  wc.hIcon			= LoadIcon(hInstance, MAKEINTRESOURCE(IDR_MAINFRAME));
  wc.hCursor		= 0;
  wc.hbrBackground	= (HBRUSH) GetStockObject(WHITE_BRUSH);
  wc.lpszMenuName	= 0;
  wc.lpszClassName	= szWindowClass;
  
  return RegisterClass(&wc);
}

BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
	HWND	hWnd;
	int		nStyle = 0;

	g_hInst = hInstance;		// Store instance handle in our global variable
	wmsstv_diag_begin_w(NULL, s_cliDiagLog);
	wmsstv_i18n_init(hInstance, s_cliLang[0] ? s_cliLang : NULL);
	wmsstv_diag_logf("init", "lang=%s aygshell=%d force_ce5=%d",
		wmsstv_i18n_current_code(), wmsstv_sh_is_aygshell_available() ? 1 : 0, wmsstv_sh_is_force_ce5());

#ifdef WIN32_PLATFORM_PSPC
	{ 
		TCHAR buf[80];
		// Either "PocketPC" or "SmartPhone" expected here.
		s_bIsSmartPhone = 
			SystemParametersInfo(SPI_GETPLATFORMTYPE, sizeof(buf), buf, 0) && 
			_wcsicmp(buf, _T("smartphone")) == 0;
	}
#endif /* WIN32_PLATFORM_PSPC */

	// Initialize classes
	MyRegisterClass(hInstance, szWindowClass);
	waterfall_register_class(hInstance);
	sliderpopup_register_class(g_hInst);
	trx_register_classes(g_hInst);
	sstv_view_register_class(hInstance);
#ifdef USE_RXVIEW
	rxview_register_class(g_hInst);
#endif /* USE_RXVIEW */

	memset(s_aChannels, 0, sizeof(Trx*) * CHANNELS_MAX);

	nStyle = WS_VISIBLE;
#ifdef _WIN32_WCE
  #ifndef WIN32_PLATFORM_PSPC
//	nStyle |= WS_OVERLAPPED;
  #endif /* WIN32_PLATFORM_PSPC */
#else /* _WIN32_WCE */
	nStyle |= WS_OVERLAPPEDWINDOW;
	s_hMenuTools			= CreatePopupMenu();
	s_hMenuSstv				= CreatePopupMenu();
	s_hMenuChannels			= CreatePopupMenu();
	s_hMenuModem			= CreatePopupMenu();
	s_hMenuMacros			= CreatePopupMenu();
	s_hMenuCAT				= CreatePopupMenu();

//	dbgwaterfall_register_class(hInstance);
//	dbgwaterfall_init(&s_DbgWaterfall);	
#endif /* _WIN32_WCE */

	hWnd = CreateWindow(szWindowClass, szTitle, nStyle,
		CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, hInstance, NULL);
	s_hWndMain = hWnd;

	sndmodem_init(&s_SndModem, s_hWndMain, s_aChannels, CHANNELS_MAX, &s_Waterfall);
	trxctrl_init(&g_TrxCtrl);
	fix_fft_initialize();
	waterfall_init(&s_Waterfall);
	macro_load();
	stninfo_load();
	dxinfo_init(&s_DxInfo, &g_StnInfo);
	waterfall_create(&s_Waterfall, WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE, 0, 0, 240, 100, hWnd, hInstance);
	sliderpopup_init(&s_SliderPopup);
	s_pSstvView = sstv_view_create(hWnd, hInstance, sstv_ptt_bridge, NULL);
	if (s_pSstvView) sstv_view_set_smartphone_mode(s_pSstvView, s_bIsSmartPhone ? 1 : 0);
	SyncSstvCallsignFromStnInfo();

#ifndef _WIN32_WCE
//	dbgwaterfall_create(&s_DbgWaterfall, WS_CAPTION | WS_POPUPWINDOW  | WS_CLIPSIBLINGS | WS_VISIBLE, 
//		0, 0, 2200, 300, 0, hInstance);
#endif /* _WIN32_WCE */

	if (! hWnd)
		return FALSE;

	if (! s_bGuiCapture) {
		wmsstv_app_config_t cfg;
		wmsstv_config_load_w(&cfg, NULL);
		s_bSstvWorkspace = cfg.default_workspace_sstv ? TRUE : FALSE;
	} else {
		s_bSstvWorkspace = TRUE;
	}
	/* Populate all menus (Tools, SSTV, Channels, Macros, CAT) immediately at startup,
	 * even when SSTV workspace skips PocketDigi's legacy sndmodem_start_recording(). */
	UpdateMainMenuBar(0);
#ifdef _WIN32_WCE
	/* On WM5/WM6 (aygshell), CreateWindow(CW_USEDEFAULT) initially extends behind the
	 * bottom SHCreateMenuBar until the first WM_SETTINGCHANGE/menu tap. Shrink the
	 * main window immediately above the bottom menu bar so buttons are never occluded. */
	if (wmsstv_sh_is_aygshell_available() && s_hWndCommandBar != 0 && s_hWndMain != 0) {
		RECT rcWin, rcMB;
		if (GetWindowRect(s_hWndMain, &rcWin) && GetWindowRect(s_hWndCommandBar, &rcMB)) {
			if (rcMB.top > rcWin.top && rcWin.bottom > rcMB.top) {
				MoveWindow(s_hWndMain, rcWin.left, rcWin.top,
					rcWin.right - rcWin.left, rcMB.top - rcWin.top, TRUE);
			}
		}
	}
#endif /* _WIN32_WCE */
    DoLayout();
	if (! s_bSstvWorkspace) {
		sndmodem_start_recording(&s_SndModem);
		SetFocus(s_aChannels[s_iChannelActive]->hWndSend);
	}
	UpdateWindowTitleLocalized();
	if (s_bGuiCapture) {
		SetTimer(hWnd, 99, 300, 0);
	}
	return TRUE;
}

#ifdef _WIN32_WCE
void trx_set_scope(int *data, int len, BOOL autoscale)
{
/*
	HDC hDC = ::GetDC(s_hWndMain);
	RECT rect;
	rect.left   = 0;
	rect.top    = 151;
	rect.right  = 16;
	rect.bottom = 180;
	::ScrollWindowEx(s_hWndMain, 16, 0, &rect, 0, 0, 0, 0);
	for (UINT i = 0; i < 16; ++ i)
		::SetPixel(hDC, i, 180 - (data[i] >> 9), RGB(0, 0, 0));
	::ReleaseDC(s_hWndMain, hDC);
	*/
//FIXME
//	Miniscope *m = MINISCOPE(lookup_widget(appwindow, "miniscope"));
//	miniscope_set_data(m, data, len, autoscale);
}
#endif /* _WIN32_WCE */

extern "C" void UpdateMenuChannels()
{
	int   i;
	HMENU hMenuChannels = s_hMenuChannels;
	HMENU hMenuModem	= s_hMenuModem;
	HMENU hMenuModes	= 0;
	HMENU hMenuID		= 0;
	Trx  *pChannel		= (s_iChannelActive == -1) ? 0 : s_aChannels[s_iChannelActive];
	TCHAR buf[256];
	int   nEnabledOnRX	= (s_iTXMode == 0) ? MF_ENABLED : MF_GRAYED;
	int   nChannels	 = 0;

	if (s_hMenuChannels == 0)
		return;

	// Remove all items

	if (s_bIsSmartPhone) {
		/* Detach persistent Tools & CAT submenus before deleting remaining items. */
		for (i = 0; i < 2; ++ i)
			RemoveMenu(s_hMenuChannels, 0, MF_BYPOSITION);
	}

	for (i = 0; i < 30; ++ i)
		if (! DeleteMenu(s_hMenuChannels, 0, MF_BYPOSITION))
			break;

	if (hMenuModem) {
		for (i = 0; i < 30; ++ i)
			if (! DeleteMenu(hMenuModem, 0, MF_BYPOSITION))
				break;
	} else
		hMenuModem = hMenuChannels;

	if (s_bIsSmartPhone) {
		HMENU hMenuSstvSph = CreatePopupMenu();
		PopulateSstvMenu(hMenuSstvSph);
		hMenuChannels = CreatePopupMenu();
		AppendMenuW(s_hMenuChannels, MF_ENABLED | MF_STRING | MF_POPUP, (UINT_PTR)s_hMenuTools,  wmsstv_tr(STR_MENU_TOOLS_SHORT));
		AppendMenuW(s_hMenuChannels, MF_ENABLED | MF_STRING | MF_POPUP, (UINT_PTR)s_hMenuCAT,    L"CAT");
		AppendMenuW(s_hMenuChannels, MF_ENABLED | MF_STRING | MF_POPUP, (UINT_PTR)hMenuSstvSph,  L"SSTV");
		AppendMenuW(s_hMenuChannels, MF_ENABLED | MF_STRING | MF_POPUP, (UINT_PTR)hMenuChannels, wmsstv_tr(STR_MENU_CHANNELS_SHORT));
		AppendMenuW(s_hMenuChannels, MF_ENABLED | MF_SEPARATOR, 0, 0);
	}

	for (i = 0; i < CHANNELS_MAX; ++ i)
		if (s_aChannels[i] != 0) {
			TCHAR strChannel[11];
			_tcscpy(strChannel, _T("Channel &0"));
			strChannel[9] += i;
			AppendMenu(hMenuChannels, nEnabledOnRX | MF_STRING, ID_CHANNEL0 + i, strChannel);
			++ nChannels;
		}

	CheckMenuRadioItem(hMenuChannels, ID_CHANNEL0, ID_CHANNEL0 + CHANNELS_MAX - 1,
		ID_CHANNEL0 + s_iChannelActive, MF_BYCOMMAND);

	hMenuModes = CreatePopupMenu();
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_PSK,		_T("&PSK"));
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_RTTY,		_T("&RTTY")); 
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_CW,		_T("&CW"));
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_MFSK16,	_T("&MFSK16"));
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_THROB,		_T("&THROB"));
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_THROBX,	_T("THROB&X"));
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_FELDHELL,	_T("&FELDHELL"));
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_OLIVIA,	_T("&OLIVIA"));
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_CONTESTIA,	_T("&CONTESTIA"));
	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_RTTYM,		_T("RTTY&M"));
	AppendMenu(hMenuModes, MF_GRAYED  | MF_STRING, ID_MODE_AX25,		_T("&AX25"));
//	AppendMenu(hMenuModes, nEnabledOnRX | MF_STRING, ID_MODE_MFSK8,		_T("MFSK8"));

	CheckMenuRadioItem(hMenuModes, ID_MODE_PSK, ID_MODE_AX25,
		ID_MODE_PSK + pChannel->mode, MF_BYCOMMAND);

	AppendMenuW(hMenuChannels, MF_ENABLED   | MF_SEPARATOR, 0, 0);
	AppendMenuW(hMenuChannels, ((s_iTXMode == 0 && nChannels < CHANNELS_MAX) ? MF_ENABLED : MF_GRAYED) | MF_STRING, 
		ID_CHANNEL_NEW,			 wmsstv_tr(STR_CH_NEW));
	AppendMenuW(hMenuChannels, ((s_iTXMode == 0 && nChannels > 1) ? MF_ENABLED : MF_GRAYED) | MF_STRING, 
		ID_CHANNEL_CLOSE,		 wmsstv_tr(STR_CH_CLOSE));
	AppendMenuW(hMenuChannels, ((nChannels > 1) ? MF_ENABLED : MF_GRAYED) | MF_STRING, 
		ID_CHANNEL_CLOSE_OTHERS, wmsstv_tr(STR_CH_CLOSE_OTHERS));
	if (! s_bIsSmartPhone && ! s_hMenuModem)
		AppendMenu(hMenuChannels, MF_ENABLED   | MF_SEPARATOR, 0, 0);

	if (pChannel->pQso->strCall != 0 && _tcsicmp(pChannel->pQso->strCall, _T("")))
		_stprintf(buf, _T("&QSO:\t%s"), pChannel->pQso->strCall);
	else
		_stprintf(buf, _T("&QSO:\tNone"));
	AppendMenu(hMenuModem, MF_ENABLED | MF_STRING, ID_CHANNEL_QSOEDIT, buf);

	AppendMenuW(hMenuModem, MF_ENABLED | MF_STRING, ID_LOGGING, wmsstv_tr(STR_CH_LOGGING));
	if (pChannel->log.hFile)
		CheckMenuItem(hMenuModem, ID_LOGGING, MF_BYCOMMAND | MF_CHECKED);

	_stprintf(buf, _T("&Mode:\t%s"), trx_mode_names[pChannel->mode]);
	AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING | MF_POPUP,  (UINT_PTR)hMenuModes, buf);

	if (pChannel->mode == MODE_PSK) {
		HMENU hMenuSubmodes = CreatePopupMenu();
		for (i = ID_SUBMODE_PSK_BPSK31; i <= ID_SUBMODE_PSK_PSK63F; ++ i)
			AppendMenu(hMenuSubmodes, nEnabledOnRX | MF_STRING, i, submode_psk_names[i - ID_SUBMODE_PSK_BPSK31]);
		CheckMenuRadioItem(hMenuSubmodes, ID_SUBMODE_PSK_BPSK31, ID_SUBMODE_PSK_PSK63F,
			pChannel->submode, MF_BYCOMMAND);
		_stprintf(buf, _T("&Submode:\t%s"), submode_psk_names[pChannel->submode - ID_SUBMODE_PSK_BPSK31]);
		AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING | MF_POPUP,  (UINT_PTR)hMenuSubmodes, buf);
	} else if (pChannel->mode == MODE_THROB || pChannel->mode == MODE_THROBX) {
		HMENU hMenuSubmodes = CreatePopupMenu();
		for (i = ID_SUBMODE_TPS1; i < ID_SUBMODE_TPS4; ++ i)
			AppendMenu(hMenuSubmodes, nEnabledOnRX | MF_STRING, i, submode_throb_names[i - ID_SUBMODE_TPS1]);
		if (pChannel->mode == MODE_THROB)
			AppendMenu(hMenuSubmodes, nEnabledOnRX | MF_STRING, i, submode_throb_names[i - ID_SUBMODE_TPS1]);
		CheckMenuRadioItem(hMenuSubmodes, ID_SUBMODE_TPS1, ID_SUBMODE_TPS4,
			pChannel->submode, MF_BYCOMMAND);
		_stprintf(buf, _T("&Submode:\t%s"), submode_throb_names[pChannel->submode - ID_SUBMODE_TPS1]);
		AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING | MF_POPUP,  (UINT_PTR)hMenuSubmodes, buf);
	} else if (pChannel->mode == MODE_OLIVIA || pChannel->mode == MODE_CONTESTIA || pChannel->mode == MODE_RTTYM) {
		HMENU hMenuSubmodes = CreatePopupMenu();
		for (i = ID_SUBMODE_4_250; i <= ID_SUBMODE_32_1K; ++ i)
			AppendMenu(hMenuSubmodes, nEnabledOnRX | MF_STRING, i, submode_olivia_names[i - ID_SUBMODE_4_250]);
		CheckMenuRadioItem(hMenuSubmodes, ID_SUBMODE_4_250, ID_SUBMODE_32_1K,
			pChannel->submode, MF_BYCOMMAND);
		_stprintf(buf, _T("&Submode:\t%s"), submode_olivia_names[pChannel->submode - ID_SUBMODE_4_250]);
		AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING | MF_POPUP,  (UINT_PTR)hMenuSubmodes, buf);
	} else if (pChannel->mode == MODE_RTTY) {
		HMENU hMenuSubmodes = CreatePopupMenu();
		for (i = ID_SUBMODE_RTTY_HAM_45_170; i <= ID_SUBMODE_RTTY_DWD_50_450; ++ i)
			AppendMenu(hMenuSubmodes, nEnabledOnRX | MF_STRING, i, submode_rtty_names[i - ID_SUBMODE_RTTY_HAM_45_170]);
		CheckMenuRadioItem(hMenuSubmodes, ID_SUBMODE_RTTY_HAM_45_170, ID_SUBMODE_RTTY_DWD_50_450,
			pChannel->submode, MF_BYCOMMAND);
		_stprintf(buf, _T("&Submode:\t%s"), submode_rtty_names[pChannel->submode - ID_SUBMODE_RTTY_HAM_45_170]);
		AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING | MF_POPUP,  (UINT_PTR)hMenuSubmodes, buf);
	}

	hMenuID = CreatePopupMenu();
	AppendMenu(hMenuID, nEnabledOnRX | MF_STRING, ID_RSID_RX,				_T("RSID &RX"));
	AppendMenu(hMenuID, nEnabledOnRX | MF_STRING, ID_RSID_RX_CONTINUOUS,	_T("RSID RX &Continuous"));
	AppendMenu(hMenuID, nEnabledOnRX | MF_STRING, ID_RSID_TX,				_T("RSID &TX"));
	AppendMenu(hMenuID, MF_ENABLED | MF_SEPARATOR, 0, 0);
	AppendMenu(hMenuID, nEnabledOnRX | MF_STRING, ID_RSID_500,				_T("RX +-&250Hz"));
	AppendMenu(hMenuID, nEnabledOnRX | MF_STRING, ID_RSID_1K,				_T("RX +-&500Hz"));
	AppendMenu(hMenuID, nEnabledOnRX | MF_STRING, ID_RSID_WIDE,				_T("RX &Wide"));
	if (pChannel->bRSID_RX_Enabled)
		CheckMenuItem(hMenuID, ID_RSID_RX, MF_BYCOMMAND | MF_CHECKED);
	if (pChannel->bRSID_TX_Enabled)
		CheckMenuItem(hMenuID, ID_RSID_TX, MF_BYCOMMAND | MF_CHECKED);
	if (! pChannel->bRSID_RX_Enabled) {
		EnableMenuItem(hMenuID, ID_RSID_RX_CONTINUOUS,	MF_BYCOMMAND | MF_GRAYED);
		EnableMenuItem(hMenuID, ID_RSID_500,			MF_BYCOMMAND | MF_GRAYED);
		EnableMenuItem(hMenuID, ID_RSID_1K,				MF_BYCOMMAND | MF_GRAYED);
		EnableMenuItem(hMenuID, ID_RSID_WIDE,			MF_BYCOMMAND | MF_GRAYED);
	} else if (pChannel->bRSID_RX_Continuous)
		CheckMenuItem(hMenuID, ID_RSID_RX_CONTINUOUS, MF_BYCOMMAND | MF_CHECKED);
	CheckMenuRadioItem(hMenuID, ID_RSID_500, ID_RSID_WIDE,
		pChannel->nRSID_Bandwidth + ID_RSID_500, MF_BYCOMMAND);
	_tcscpy(buf, _T("RS&ID\t"));
	if (! pChannel->bRSID_RX_Enabled && ! pChannel->bRSID_TX_Enabled)
		_tcscat(buf, _T("Off"));
	else if (pChannel->bRSID_RX_Enabled && pChannel->bRSID_TX_Enabled)
		_tcscat(buf, _T("RX/TX"));
	else if (pChannel->bRSID_RX_Enabled)
		_tcscat(buf, _T("RX"));
	else
		_tcscat(buf, _T("TX"));
	AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING | MF_POPUP,  (UINT_PTR)hMenuID, buf);

	if (pChannel->mode == MODE_PSK || pChannel->mode == MODE_MFSK16 ||
		pChannel->mode == MODE_THROB || pChannel->mode == MODE_THROBX) {
		AppendMenu(hMenuModem, MF_ENABLED | MF_STRING, ID_AFC, _T("A&FC"));
		if (pChannel->afcon)
			CheckMenuItem(hMenuModem, ID_AFC, MF_BYCOMMAND | MF_CHECKED);
	} 

	if (pChannel->mode == MODE_PSK || pChannel->mode == MODE_MFSK16 ||
		pChannel->mode == MODE_OLIVIA || pChannel->mode == MODE_CONTESTIA || pChannel->mode == MODE_RTTYM) {
		if (pChannel->squelchon)
			_stprintf(buf, _T("SQ&L:\t%3d%%"), pChannel->iSquelchThreshold);
		else
			_stprintf(buf, _T("SQ&L:\tOff"));
		AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING, ID_SQLTHR, buf);
		if (pChannel->squelchon)
			CheckMenuItem(hMenuModem, ID_SQLTHR, MF_BYCOMMAND | MF_CHECKED);
	}

	if (pChannel->mode == MODE_PSK) {
		HMENU hMenuSync = CreatePopupMenu();
		AppendMenu(hMenuSync, MF_ENABLED | MF_STRING, ID_SYNCSPEED2,  _T("Slow (DX)"));
		AppendMenu(hMenuSync, MF_ENABLED | MF_STRING, ID_SYNCSPEED1,  _T("Normal"));
		AppendMenu(hMenuSync, MF_ENABLED | MF_STRING, ID_SYNCSPEED0,  _T("Fast (Contest)"));
		_stprintf(buf, _T("S&ync:\t%s"), (pChannel->nSyncSpeed == 0) ? _T("Fast") : ((pChannel->nSyncSpeed == 1) ? _T("Normal") : _T("Slow")));
		AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING | MF_POPUP,  (UINT_PTR)hMenuSync, buf);
		CheckMenuRadioItem(hMenuSync, ID_SYNCSPEED0, ID_SYNCSPEED2, ID_SYNCSPEED0 + pChannel->nSyncSpeed, MF_BYCOMMAND);
	}

	AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING, ID_TXLOCK, _T("TX Loc&k"));
	if (pChannel->bTxLock)
		CheckMenuItem(hMenuModem, ID_TXLOCK, MF_BYCOMMAND | MF_CHECKED);

	if (pChannel->bRSID_RX_Enabled || pChannel->bRSID_TX_Enabled || pChannel->mode == MODE_RTTY || 
		(pChannel->mode == MODE_PSK && pChannel->submode == ID_SUBMODE_PSK_QPSK31) || 
		pChannel->mode == MODE_MFSK16 || pChannel->mode == MODE_MFSK8 ||
		pChannel->mode == MODE_THROB || pChannel->mode == MODE_THROBX ||
		pChannel->mode == MODE_OLIVIA || pChannel->mode == MODE_CONTESTIA || pChannel->mode == MODE_RTTYM) {
		AppendMenu(hMenuModem, MF_ENABLED | MF_STRING, ID_REVERSE, _T("&Reverse"));
		if (pChannel->reverse)
			CheckMenuItem(hMenuModem, ID_REVERSE, MF_BYCOMMAND | MF_CHECKED);
	} else if (pChannel->mode == MODE_CW) {
		HMENU hMenuBW    = CreatePopupMenu();
		HMENU hMenuTaps  = CreatePopupMenu();
		HMENU hMenuSpeed = CreatePopupMenu();
		int   iValue	 = 0;
		AppendMenu(hMenuBW, nEnabledOnRX | MF_STRING, ID_CWFILTWIDTH_10,  _T(" &10 Hz"));
		AppendMenu(hMenuBW, nEnabledOnRX | MF_STRING, ID_CWFILTWIDTH_20,  _T(" &20 Hz"));
		AppendMenu(hMenuBW, nEnabledOnRX | MF_STRING, ID_CWFILTWIDTH_30,	_T(" &30 Hz"));
		AppendMenu(hMenuBW, nEnabledOnRX | MF_STRING, ID_CWFILTWIDTH_70,	_T(" &70 Hz"));
		AppendMenu(hMenuBW, nEnabledOnRX | MF_STRING, ID_CWFILTWIDTH_150,	_T("1&50 Hz"));
		AppendMenu(hMenuBW, nEnabledOnRX | MF_STRING, ID_CWFILTWIDTH_300,	_T("&300 Hz"));
		CheckMenuRadioItem(hMenuBW, ID_CWFILTWIDTH_10, ID_CWFILTWIDTH_300,  ID_CWFILTWIDTH_10 + pChannel->cw_bandwidth, MF_BYCOMMAND);
		switch (pChannel->cw_bandwidth) {
			case 0: iValue = 10; break;
			case 1: iValue = 20; break;
			case 2: iValue = 30; break;
			case 3: iValue = 70; break;
			case 4: iValue = 150; break;
			case 5: iValue = 300; break;
		}
		_stprintf(buf, _T("Filter BW:\t%d Hz"), iValue);
		AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING | MF_POPUP,  (UINT_PTR)hMenuBW, buf);

		AppendMenu(hMenuSpeed, nEnabledOnRX | MF_STRING, ID_CWWPMRX_1,  _T(" 1 WPM"));
		AppendMenu(hMenuSpeed, nEnabledOnRX | MF_STRING, ID_CWWPMRX_2,  _T(" 2 WPM"));
		AppendMenu(hMenuSpeed, nEnabledOnRX | MF_STRING, ID_CWWPMRX_5,  _T(" 5 WPM"));
		AppendMenu(hMenuSpeed, nEnabledOnRX | MF_STRING, ID_CWWPMRX_10, _T("10 WPM"));
		AppendMenu(hMenuSpeed, nEnabledOnRX | MF_STRING, ID_CWWPMRX_20, _T("20 WPM"));
		AppendMenu(hMenuSpeed, nEnabledOnRX | MF_STRING, ID_CWWPMRX_40, _T("40 WPM"));
		AppendMenu(hMenuSpeed, nEnabledOnRX | MF_STRING, ID_CWWPMRX_60, _T("60 WPM"));
		CheckMenuRadioItem(hMenuSpeed, ID_CWWPMRX_1, ID_CWWPMRX_60, ID_CWWPMRX_1 + pChannel->cw_rxspeed, MF_BYCOMMAND);
		switch (pChannel->cw_rxspeed) {
			case 0: iValue = 1; break;
			case 1: iValue = 2; break;
			case 2: iValue = 5; break;
			case 3: iValue = 10; break;
			case 4: iValue = 20; break;
			case 5: iValue = 40; break;
			case 6: iValue = 60; break;
		}
		_stprintf(buf, _T("Max &RX spd:\t%d WPM"), iValue);
		AppendMenu(hMenuModem, nEnabledOnRX | MF_STRING | MF_POPUP,  (UINT_PTR)hMenuSpeed, buf);

		_stprintf(buf, _T("&TX speed:\t%d WPM"), pChannel->cw_txspeed);
		AppendMenu(hMenuModem, MF_ENABLED | MF_STRING, ID_CWWPMTX, buf);
	}
}

extern "C" void cw_set_bandwidth(Trx *trx);
extern "C" void cw_set_txspeed(Trx *trx);

static void SwitchMode(Trx *trx, trx_mode_t nModeNew)
{
	if (trx_is_sending(trx) || trx->mode == nModeNew)
		return;
	trx->mode		= nModeNew;
	trx->submode	= 0;
	trx_initmodem(trx);
	UpdateMenuChannels();
	macro_update_menu(s_hMenuMacros);
	waterfall_draw_ruler(&s_Waterfall, 0);
}

static void SwitchSubmode(Trx *trx, int nSubmodeNew)
{
	if (trx_is_sending(trx) || trx->submode == nSubmodeNew)
		return;
	trx->submode	= nSubmodeNew;
	trx_initmodem(trx);
	UpdateMenuChannels();
	macro_update_menu(s_hMenuMacros);
	waterfall_draw_ruler(&s_Waterfall, 0);
}

extern "C" void RsIdSetModeSubmodeFreq(trx_mode_t nModeNew, int nSubmodeNew, int iFreqNew)
{
	Trx *trx = (s_iChannelActive == -1) ? 0 : s_aChannels[s_iChannelActive];
	if (trx == 0 || trx_is_sending(trx))
		return;
	if (trx->mode != nModeNew || trx->submode != nSubmodeNew) {
		trx->mode		= nModeNew;
		trx->submode	= nSubmodeNew;
		trx_initmodem(trx);
		UpdateMenuChannels();
		macro_update_menu(s_hMenuMacros);
	}
	trx->nRxFrequency = iFreqNew;
	trx->nTxFrequency = iFreqNew;
	trx->bTxLock	  = FALSE;
	if (! trx->bRSID_RX_Continuous)
		trx->bRSID_RX_Enabled = FALSE;
	waterfall_draw_ruler(&s_Waterfall, 0);
}

static void AppendSstvItem(HMENU hMenu, UINT id, wmsstv_str_id_t sid, wchar_t sph_key)
{
	if (s_bIsSmartPhone && sph_key) {
		wchar_t buf[64];
		_snwprintf(buf, 63, L"[%c] %s", sph_key, wmsstv_tr(sid));
		buf[63] = L'\0';
		AppendMenuW(hMenu, MF_ENABLED | MF_STRING, id, buf);
	} else {
		AppendMenuW(hMenu, MF_ENABLED | MF_STRING, id, wmsstv_tr(sid));
	}
}

static void PopulateSstvMenu(HMENU hMenu)
{
	if (!hMenu) return;
	for (int i = 0; i < 32; ++i)
		if (!DeleteMenu(hMenu, 0, MF_BYPOSITION))
			break;
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING, ID_WORKSPACE_SSTV,     wmsstv_tr(STR_SSTV_WS_SSTV));
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING, ID_WORKSPACE_DIGI,     wmsstv_tr(STR_SSTV_WS_DIGI));
	AppendMenuW(hMenu, MF_ENABLED | MF_SEPARATOR, 0, 0);
	AppendSstvItem(hMenu, ID_SSTV_START_RX,      STR_SSTV_START_RX,      L'1');
	AppendSstvItem(hMenu, ID_SSTV_START_TX,      STR_SSTV_START_TX,      L'2');
	AppendSstvItem(hMenu, ID_SSTV_STOP,          STR_SSTV_STOP_AUDIO,    L'3');
	AppendSstvItem(hMenu, ID_SSTV_RESYNC,        STR_SSTV_RESYNC,        L'0');
	AppendMenuW(hMenu, MF_ENABLED | MF_SEPARATOR, 0, 0);
	AppendSstvItem(hMenu, ID_SSTV_LOAD_IMAGE,    STR_SSTV_LOAD_IMAGE,    L'4');
	AppendSstvItem(hMenu, ID_SSTV_SAVE_PNG,      STR_SSTV_SAVE_PNG,      L'5');
	AppendSstvItem(hMenu, ID_SSTV_LOAD_TESTCARD, STR_SSTV_LOAD_TESTCARD, L'6');
	AppendSstvItem(hMenu, ID_SSTV_OVERLAY_DLG,   STR_SSTV_OVERLAY,       L'7');
	{
		HMENU hFit = CreatePopupMenu();
		AppendMenuW(hFit, MF_ENABLED | MF_STRING, ID_SSTV_FIT_CROP,      wmsstv_tr(STR_IMG_FIT_CROP));
		AppendMenuW(hFit, MF_ENABLED | MF_STRING, ID_SSTV_FIT_LETTERBOX, wmsstv_tr(STR_IMG_FIT_LETTERBOX));
		AppendMenuW(hFit, MF_ENABLED | MF_STRING, ID_SSTV_FIT_STRETCH,   wmsstv_tr(STR_IMG_FIT_STRETCH));
		if (s_pSstvView) sstv_view_update_menu_checks(s_pSstvView, hFit);
		AppendMenuW(hMenu, MF_ENABLED | MF_POPUP, (UINT_PTR)hFit, wmsstv_tr(STR_MENU_IMG_FIT));
	}
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING, ID_SSTV_DECODE_WAV,    wmsstv_tr(STR_SSTV_DECODE_WAV));
	AppendMenuW(hMenu, MF_ENABLED | MF_SEPARATOR, 0, 0);
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING, ID_SSTV_SLANT_AUTO,    wmsstv_tr(STR_SSTV_SLANT_AUTO));
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING, ID_SSTV_SLANT_MINUS,   wmsstv_tr(STR_SSTV_SLANT_MINUS));
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING, ID_SSTV_SLANT_PLUS,    wmsstv_tr(STR_SSTV_SLANT_PLUS));
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING, ID_SSTV_SLANT_ZERO,    wmsstv_tr(STR_SSTV_SLANT_ZERO));
	AppendMenuW(hMenu, MF_ENABLED | MF_SEPARATOR, 0, 0);
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING, ID_SSTV_OPT_AUTOSAVE,  wmsstv_tr(STR_SSTV_OPT_AUTOSAVE));
	AppendMenuW(hMenu, MF_ENABLED | MF_STRING, ID_SSTV_OPT_BACKLIGHT, wmsstv_tr(STR_SSTV_OPT_BACKLIGHT));
	CheckMenuItem(hMenu, ID_WORKSPACE_SSTV, MF_BYCOMMAND | (s_bSstvWorkspace ? MF_CHECKED : MF_UNCHECKED));
	CheckMenuItem(hMenu, ID_WORKSPACE_DIGI, MF_BYCOMMAND | (!s_bSstvWorkspace ? MF_CHECKED : MF_UNCHECKED));
	if (s_pSstvView) sstv_view_update_menu_checks(s_pSstvView, hMenu);
}

static void SwitchWorkspace(BOOL bToSstv)
{
	if (s_bSstvWorkspace == bToSstv)
		return;
	if (bToSstv) {
		Trx *trx = (s_iChannelActive == -1) ? 0 : s_aChannels[s_iChannelActive];
		if (trx && trx_is_sending(trx)) {
			trx->stopflag = TRUE;
			trx->state    = TRX_STATE_TXFLUSH;
			sndmodem_stop_playing(&s_SndModem);
		}
		sndmodem_stop_recording(&s_SndModem, FALSE);
		s_bSstvWorkspace = TRUE;
		UpdateWindowTitleLocalized();
		DoLayout();
	} else {
		if (s_pSstvView) sstv_view_stop_audio(s_pSstvView);
		s_bSstvWorkspace = FALSE;
		UpdateWindowTitleLocalized();
		DoLayout();
		sndmodem_start_recording(&s_SndModem);
		if (s_iChannelActive != -1 && s_aChannels[s_iChannelActive])
			SetFocus(s_aChannels[s_iChannelActive]->hWndSend);
	}
	if (s_hMenuSstv) PopulateSstvMenu(s_hMenuSstv);
#ifdef _WIN32_WCE
	if (s_bIsSmartPhone) UpdateMainMenuBar(s_iTXMode);
#endif
	{
		wmsstv_app_config_t cfg;
		wmsstv_config_load_w(&cfg, NULL);
		cfg.default_workspace_sstv = s_bSstvWorkspace ? 1 : 0;
		wmsstv_config_save_w(&cfg, NULL);
	}
}

static void ApplyLanguageSwitch(const char *code_or_auto)
{
	if (!wmsstv_i18n_select(code_or_auto, 1)) return;
	UpdateWindowTitleLocalized();
	UpdateMainMenuBar(s_iTXMode);
	if (s_pSstvView) sstv_view_retranslate(s_pSstvView);
}

LRESULT OnCommand(HWND hWnd, WPARAM wParam, LPARAM lParam)
{
	int wmId    = LOWORD(wParam);
	int wmEvent = HIWORD(wParam);

	if (wmId == ID_WORKSPACE_SSTV) { SwitchWorkspace(TRUE);  return 0; }
	if (wmId == ID_WORKSPACE_DIGI) { SwitchWorkspace(FALSE); return 0; }
	if (wmId == ID_TOOLS_DSP_BENCH) { wmsstv_show_dsp_dialog(hWnd, g_hInst); return 0; }
	if (wmId == ID_LANG_AUTO) { ApplyLanguageSwitch("auto"); return 0; }
	if (wmId >= ID_LANG_FIRST && wmId < ID_LANG_FIRST + WMSSTV_I18N_MAX_LANGS) {
		const wmsstv_lang_info_t *li = wmsstv_i18n_get_info(wmId - ID_LANG_FIRST);
		if (li) ApplyLanguageSwitch(li->code);
		return 0;
	}
	if (wmId >= ID_SSTV_START_RX && wmId <= ID_SSTV_OPT_BACKLIGHT) {
		if (!s_bSstvWorkspace) SwitchWorkspace(TRUE);
		if (s_pSstvView) {
			sstv_view_handle_command(s_pSstvView, wmId);
			if (s_hMenuSstv) PopulateSstvMenu(s_hMenuSstv);
			if (s_bIsSmartPhone && s_bSstvWorkspace && s_hMenuMacros) PopulateSstvMenu(s_hMenuMacros);
		}
		return 0;
	}

	// First kill the AutoCQ
	if (wmId != ID_SENDBUF) {
		sndmodem_kill_autocq(&s_SndModem);
		if (wmId != ID_CWWPMTXRES   && wmId != ID_SQLTHRRES		 &&
			wmId != ID_TXVOLUMERES  && wmId != ID_TXBUFFERSRES	 &&
			wmId != ID_RXHISTORYRES && wmId != ID_WFTHRESHOLDRES &&
			wmId != ID_WFRANGERES) {
			SetFocus(s_aChannels[s_iChannelActive]->hWndSend);
			sliderpopup_close(&s_SliderPopup);
		}
	}

	Trx *trx	  = s_aChannels[s_iChannelActive];
	BOOL bSending = trx_is_sending(trx);

	if (wmId >= ID_CHANNEL0 && wmId <= ID_CHANNEL9) {
		if (trx_is_sending(trx))
			return 0;
		int iChannel = wmId - ID_CHANNEL0;
		s_iChannelActive = iChannel;
		UpdateMenuChannels();
		waterfall_draw_ruler(&s_Waterfall, 0);
		DoLayout();
		return 0;
	}

	if (wmId >= ID_CHANNEL_CLOSE0 && wmId <= ID_CHANNEL_CLOSE9) {
		int iChannel = wmId - ID_CHANNEL_CLOSE0;
		if (iChannel == s_iChannelActive)
			return 0;
		trx_free(s_aChannels[iChannel]);
		s_aChannels[iChannel] = 0;
		UpdateMenuChannels();
		waterfall_draw_ruler(&s_Waterfall, 0);
		DoLayout();
		return 0;
	}

	// Parse the menu selections:
	switch (wmId) {
	case ID_FFTSIZE_025:
	case ID_FFTSIZE_05:
	case ID_FFTSIZE_0:
	case ID_FFTSIZE_1:
	case ID_FFTSIZE_2:
	case ID_FFTSIZE_4:
	{
		waterfall_set_magnification(&s_Waterfall, (wf_mag_t)(WATERFALL_MAG_025 + wmId - ID_FFTSIZE_025), TRUE);
		waterfall_update_menu(&s_Waterfall, s_hMenuWaterfall);
		break;
	}

	case ID_WATERFALL_SPEED_HALF:
	case ID_WATERFALL_SPEED_NORMAL:
	case ID_WATERFALL_SPEED_DOUBLE:
	case ID_WATERFALL_SPEED_TRIPLE:
	case ID_WATERFALL_SPEED_4:
	case ID_WATERFALL_SPEED_8:
	case ID_WATERFALL_SPEED_12:
	case ID_WATERFALL_SPEED_16:
		waterfall_set_speed(&s_Waterfall, (wf_speed_t)(wmId + WATERFALL_SPEED_HALF - ID_WATERFALL_SPEED_HALF));
		waterfall_update_menu(&s_Waterfall, s_hMenuWaterfall);
		break;
	case ID_WATERFALL_DIRECTION_VERT_UP:
	case ID_WATERFALL_DIRECTION_VERT_DOWN:
	case ID_WATERFALL_DIRECTION_HORZ_LEFT:
	case ID_WATERFALL_DIRECTION_HORZ_RIGHT:
	{
		int id = wmId - ID_WATERFALL_DIRECTION_VERT_UP;
		waterfall_set_direction(&s_Waterfall, (wf_direction_t)(1 << id));
		waterfall_update_menu(&s_Waterfall, s_hMenuWaterfall);
		break;
	}

	case ID_WATERFALL_AVC:
		s_Waterfall.config.bAVC = ! s_Waterfall.config.bAVC;
		waterfall_update_menu(&s_Waterfall, s_hMenuWaterfall);
		break;
	case ID_TOOLS_EXIT:
	{
		PostMessage(hWnd, WM_CLOSE, 0, 0);
		break;
	}
	case ID_TRXCTRL_SETUP:
	{
		if (trx_is_sending(trx))
			return 0;
		trxctrl_edit();
		cat_update_menu(s_hMenuCAT);
		break;
	}
	case ID_SAMPLERATE_SETUP:
	{
		if (trx_is_sending(trx))
			return 0;
		sndmodem_stop_recording(&s_SndModem, FALSE);
		samplerate_edit(&s_SndModem.m_SampleRate);
		sndmodem_start_recording(&s_SndModem);
		break;
	}
	case ID_TOOLS_ABOUT:
	{
		wmsstv_show_about_dialog(hWnd, g_hInst);
		break;
	}
//	case ID_SHOWDEVINFO:
//		devinfo_show();
//		break;
	case ID_CHANNEL_NEW:
	{
		int i;
		if (bSending)
			return 0;
		for (i = 0; i < CHANNELS_MAX; ++ i)
			if (s_aChannels[i] == 0)
				break;
		if (i < CHANNELS_MAX) {
			Trx *trxOld = trx;
			Trx *trxNew = trx_new();
			s_aChannels[i] = trxNew;
			trxNew->mode	= trxOld->mode;
			trxNew->submode = trxOld->submode;
			trxNew->afcon   = trxOld->afcon;
			trxNew->reverse = trxOld->reverse;
			trxNew->bRSID_RX_Enabled    = trxOld->bRSID_RX_Enabled;
			trxNew->bRSID_TX_Enabled	= trxOld->bRSID_TX_Enabled;
			trxNew->bRSID_RX_Continuous = trxOld->bRSID_RX_Continuous;
			trxNew->nRSID_Bandwidth		= trxOld->nRSID_Bandwidth;
			trx_initmodem(trxNew);
			trx_create(trxNew, s_hWndMain, g_hInst, &s_SndModem);
			trxNew->nChannelID = i;
			s_iChannelActive = i;
			SetFocus(s_aChannels[s_iChannelActive]->hWndSend);
			UpdateMenuChannels();
			waterfall_draw_ruler(&s_Waterfall, 0);
			DoLayout();
		}
		break;
	}
	case ID_CHANNEL_CLOSE:
	{
		int i;
		if (bSending)
			return 0;
		for (i = 0; i < CHANNELS_MAX; ++ i)
			if (i != s_iChannelActive && s_aChannels[i] != 0)
				break;
		if (i < CHANNELS_MAX) {
			trx_free(trx);
			s_aChannels[s_iChannelActive] = 0;
			s_iChannelActive = i;
			UpdateMenuChannels();
			waterfall_draw_ruler(&s_Waterfall, 0);
			DoLayout();
		}
		break;
	}
	case ID_CHANNEL_CLOSE_OTHERS:
	{
		int i;
		for (i = 0; i < CHANNELS_MAX; ++ i)
			if (i != s_iChannelActive && s_aChannels[i] != 0) {
				trx_free(s_aChannels[i]);
				s_aChannels[i] = 0;
			}
		UpdateMenuChannels();
		waterfall_draw_ruler(&s_Waterfall, 0);
		DoLayout();
		break;
	}
	case ID_STARTTX:
	case ID_SENDBUF:
	case ID_TUNESTART:
	{
		if (trx_is_sending(trx))
			return 0;
		sndmodem_stop_recording(&s_SndModem, TRUE);
		trx->state = (wmId == ID_TUNESTART) ? TRX_STATE_TUNEDELAY : TRX_STATE_TXDELAY;
		trx->pModem->nOutBufLen = 0;
		trxctrl_ptt(&g_TrxCtrl, true); // PTT on
		sndmodem_start_playing(&s_SndModem, FALSE);
		trx_txloop(trx);
		break;
	}
	case ID_STOPTX:
	{
		if (! bSending || trx->stopflag)
			return 0;
		trx->stopflag = TRUE;
		UpdateMainMenuBar(2);
		break;
	}
	case ID_KILLTX:
	{
		if (! bSending)
			return 0;
		trxctrl_ptt(&g_TrxCtrl, false); // PTT off
		trx->stopflag = TRUE;
		if (g_TrxCtrl.nType == TRXCTRL_ATS3_BELL202 || g_TrxCtrl.nType == TRXCTRL_ATS3_MANCHESTER) {
			trx->state = TRX_STATE_TXSTOP;
		} else {
			// kill the active sound buffers
			trx->state = TRX_STATE_TXFLUSH;
			sndmodem_stop_playing(&s_SndModem);
			sndmodem_start_recording(&s_SndModem);
		}
		break;
	}
	case ID_SND_REPLAY:
	{
		if (bSending)
			return 0;
		sndmodem_replay(&s_SndModem);
		break;
	}
	case ID_MODE_PSK:
	case ID_MODE_RTTY:
	case ID_MODE_MFSK16:
	case ID_MODE_MFSK8:
	case ID_MODE_THROB:
	case ID_MODE_THROBX:
	case ID_MODE_FELDHELL:
	case ID_MODE_OLIVIA:
	case ID_MODE_CONTESTIA:
	case ID_MODE_RTTYM:
	case ID_MODE_AX25:
	case ID_MODE_CW:		
		SwitchMode(trx, (trx_mode_t)(wmId - ID_MODE_PSK));
		break;

	case ID_SUBMODE_PSK_BPSK31:
	case ID_SUBMODE_PSK_BPSK63:
	case ID_SUBMODE_PSK_BPSK125:
	case ID_SUBMODE_PSK_QPSK31:
	case ID_SUBMODE_PSK_PSK63F:
	case ID_SUBMODE_PSK_PSK220F:
	case ID_SUBMODE_TPS1:
	case ID_SUBMODE_TPS2:
	case ID_SUBMODE_TPS4:
	case ID_SUBMODE_4_250:
	case ID_SUBMODE_4_500:
	case ID_SUBMODE_16_500:
	case ID_SUBMODE_16_1K:
	case ID_SUBMODE_8_250:
	case ID_SUBMODE_8_500:
	case ID_SUBMODE_32_1K:
	case ID_SUBMODE_RTTY_HAM_45_170:
	case ID_SUBMODE_RTTY_HAM_45_200:
	case ID_SUBMODE_RTTY_DWD_50_85:
	case ID_SUBMODE_RTTY_DWD_50_450:
		SwitchSubmode(trx, wmId);
		break;
	case ID_RSID_RX:
		trx->bRSID_RX_Enabled = ! trx->bRSID_RX_Enabled;
		UpdateMenuChannels();
		break;
	case ID_RSID_RX_CONTINUOUS:
		trx->bRSID_RX_Continuous = ! trx->bRSID_RX_Continuous;
		UpdateMenuChannels();
		break;
	case ID_RSID_TX:
		trx->bRSID_TX_Enabled = ! trx->bRSID_TX_Enabled;
		UpdateMenuChannels();
		break;
	case ID_RSID_500:
	case ID_RSID_1K:
	case ID_RSID_WIDE:
		trx->nRSID_Bandwidth = wmId - ID_RSID_500;
		UpdateMenuChannels();
		break;
	case ID_REVERSE:
		trx->reverse = ! trx->reverse;
		UpdateMenuChannels();
		break;
	case ID_TXLOCK:
		if (trx->bTxLock) {
			trx->bTxLock = false;
			trx->nTxFrequency = trx->nRxFrequency;
		} else
			trx->bTxLock = true;
		UpdateMenuChannels();
		break;
	case ID_AFC:
		trx->afcon = ! trx->afcon;
//		trx_initmodem(trx);
		UpdateMenuChannels();
		break;
	case ID_SQL:
	{
		trx->squelchon = ! trx->squelchon;
//		trx_initmodem(trx);
		UpdateMenuChannels();
		break;
	}
	case ID_SYNCSPEED0:
	case ID_SYNCSPEED1:
	case ID_SYNCSPEED2:
		trx->nSyncSpeed = wmId - ID_SYNCSPEED0;
		UpdateMenuChannels();
		break;
	case ID_CWFILTWIDTH_10:
	case ID_CWFILTWIDTH_20:
	case ID_CWFILTWIDTH_30:
	case ID_CWFILTWIDTH_70:
	case ID_CWFILTWIDTH_150:
	case ID_CWFILTWIDTH_300:
	{
		trx->cw_bandwidth = wmId - ID_CWFILTWIDTH_10;
		cw_set_bandwidth(trx);
		UpdateMenuChannels();
		waterfall_draw_ruler(&s_Waterfall, 0);
		break;
	}
	case ID_CWFILTTAPS_64:
	case ID_CWFILTTAPS_96:
	case ID_CWFILTTAPS_128:
	case ID_CWFILTTAPS_256:
	{
		trx->cw_firtaps = wmId - ID_CWFILTTAPS_64;
		cw_set_bandwidth(trx);
		UpdateMenuChannels();
		break;
	}

	case ID_CWWPMRX_1:
	case ID_CWWPMRX_2:
	case ID_CWWPMRX_5:
	case ID_CWWPMRX_10:
	case ID_CWWPMRX_20:
	case ID_CWWPMRX_40:
	case ID_CWWPMRX_60:
	{
		trx->cw_rxspeed = wmId - ID_CWWPMRX_1;
		cw_set_bandwidth(trx);
		UpdateMenuChannels();
		break;
	}
	case ID_CWWPMTX:
	{
		sliderpopup_create(&s_SliderPopup, WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
			s_nSliderPopupX, s_nSliderPopupY, s_nSliderPopupW, MIN(s_nSliderPopupH, 180),
			_T("TX Speed"), _T("%3d WPM"), FALSE, ID_CWWPMTXRES, s_hWndMain, g_hInst);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMIN, FALSE,	8);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMAX, FALSE,	60);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETLINESIZE, 0,		1);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETPAGESIZE, 0,		5);
		sliderpopup_set_value(&s_SliderPopup, trx->cw_txspeed);
		s_SliderPopup.bUpdateOnDragging = true;
		break;
	}
	case ID_CWWPMTXRES:
	{
		trx->cw_txspeed = s_SliderPopup.iValue;
		cw_set_txspeed(trx);
		UpdateMenuChannels();
		break;
	}

	case ID_SQLTHR:
	{
		if (trx_is_sending(trx))
			return 0;
		sliderpopup_create(&s_SliderPopup, WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
			s_nSliderPopupX, s_nSliderPopupY, s_nSliderPopupW, s_nSliderPopupH, 
			_T("Squelch"), _T("%3d%%"), TRUE, ID_SQLTHRRES, s_hWndMain, g_hInst);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMIN, FALSE,	0);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMAX, FALSE,	100);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETLINESIZE, 0,		1);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETPAGESIZE, 0,		10);
		sliderpopup_set_switch(&s_SliderPopup, trx->squelchon);
		sliderpopup_set_value(&s_SliderPopup, trx->iSquelchThreshold);
		break;
	}
	case ID_SQLTHRRES:
	{
		trx->squelchon         = s_SliderPopup.bSwitchValue;
		trx->iSquelchThreshold = s_SliderPopup.iValue;
		UpdateMenuChannels();
		break;
	}

	case ID_TXVOLUME:
	{
		int vol = (int)(0.5 + (double)s_SndModem.iVolume * 100.0 / 65535.0);
		sliderpopup_create(&s_SliderPopup, WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
			s_nSliderPopupX, s_nSliderPopupY, s_nSliderPopupW, MIN(s_nSliderPopupH, 180),
			_T("TX Volume"), _T("%3d %%"), FALSE, ID_TXVOLUMERES, s_hWndMain, g_hInst);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMIN, FALSE,	1);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMAX, FALSE,	100);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETLINESIZE, 0,		1);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETPAGESIZE, 0,		5);
		sliderpopup_set_value(&s_SliderPopup, vol);
		s_SliderPopup.bUpdateOnDragging = true;
		break;
	}
	case ID_TXVOLUMERES:
	{
		int vol = (int)(0.5 + (double)s_SliderPopup.iValue * 65535.0 / 100.0);
		s_SndModem.iVolume = vol;
		break;
	}
	case ID_TXBUFFERS:
	{
		sliderpopup_create(&s_SliderPopup, WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
			s_nSliderPopupX, s_nSliderPopupY, s_nSliderPopupW, MIN(s_nSliderPopupH, 180),
			_T("TX Buffers"), _T("%2d"), FALSE, ID_TXBUFFERSRES, s_hWndMain, g_hInst);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMIN, FALSE,	2);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMAX, FALSE,	10);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETLINESIZE, 0,		1);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETPAGESIZE, 0,		5);
		sliderpopup_set_value(&s_SliderPopup, s_SndModem.nBufOutPrefetch);
		break;
	}
	case ID_TXBUFFERSRES:
	{
		s_SndModem.nBufOutPrefetch = s_SliderPopup.iValue;
		break;
	}
	case ID_RXHISTORYLEN:
	{
		sliderpopup_create(&s_SliderPopup, WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
			s_nSliderPopupX, s_nSliderPopupY, s_nSliderPopupW, s_nSliderPopupH, 
			_T("History length"), _T("%2d sec"), TRUE, ID_RXHISTORYRES, s_hWndMain, g_hInst);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMIN, FALSE,	5);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMAX, FALSE,	60);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETLINESIZE, 0,		1);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETPAGESIZE, 0,		10);
		sliderpopup_set_switch(&s_SliderPopup, s_SndModem.bHistoryEnabled);
		sliderpopup_set_value(&s_SliderPopup, s_SndModem.nHistorySeconds);
		break;
	}
	case ID_RXHISTORYRES:
	{
		sndmodem_set_replay(&s_SndModem, s_SliderPopup.bSwitchValue, s_SliderPopup.iValue);
		break;
	}
	case ID_WFTHRESHOLD:
		sliderpopup_create(&s_SliderPopup, WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
			s_nSliderPopupX, s_nSliderPopupY, s_nSliderPopupW, MIN(s_nSliderPopupH, 180),
			_T("Threshold dB"), _T("%3d db"), FALSE, ID_WFTHRESHOLDRES, s_hWndMain, g_hInst);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMIN, FALSE,	0);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMAX, FALSE,	80);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETLINESIZE, 0,		1);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETPAGESIZE, 0,		5);
		sliderpopup_set_value(&s_SliderPopup, s_Waterfall.config.iDecibelsThreshold);
		s_SliderPopup.bUpdateOnDragging = true;
		break;
	case ID_WFTHRESHOLDRES:
		s_Waterfall.config.iDecibelsThreshold = s_SliderPopup.iValue;
		break;

	case ID_WFRANGE:
		sliderpopup_create(&s_SliderPopup, WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
			s_nSliderPopupX, s_nSliderPopupY, s_nSliderPopupW, MIN(s_nSliderPopupH, 180),
			_T("Range dB"), _T("%3d db"), FALSE, ID_WFRANGERES, s_hWndMain, g_hInst);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMIN, FALSE,	0);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETRANGEMAX, FALSE,	80);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETLINESIZE, 0,		1);
		SendMessage(s_SliderPopup.hWndSlider, TBM_SETPAGESIZE, 0,		5);
		sliderpopup_set_value(&s_SliderPopup, s_Waterfall.config.iDecibelsRange);
		s_SliderPopup.bUpdateOnDragging = true;
		break;
	case ID_WFRANGERES:
		s_Waterfall.config.iDecibelsRange = s_SliderPopup.iValue;
		break;

	case ID_MACRO_EXECUTE1:
	case ID_MACRO_EXECUTE2:
	case ID_MACRO_EXECUTE3:
	case ID_MACRO_EXECUTE4:
	case ID_MACRO_EXECUTE5:
	case ID_MACRO_EXECUTE6:
	case ID_MACRO_EXECUTE7:
	case ID_MACRO_EXECUTE8:
	case ID_MACRO_EXECUTE9:
	case ID_MACRO_EXECUTE10:
	case ID_MACRO_EXECUTE11:
	case ID_MACRO_EXECUTE12:
		macro_send(trx, wmId - ID_MACRO_EXECUTE1);
		break;

	case ID_MACRO_SENDFILE:
		macro_chooseandsendfile(trx);
		break;

	case ID_MACRO_EDIT1:
	case ID_MACRO_EDIT2:
	case ID_MACRO_EDIT3:
	case ID_MACRO_EDIT4:
	case ID_MACRO_EDIT5:
	case ID_MACRO_EDIT6:
	case ID_MACRO_EDIT7:
	case ID_MACRO_EDIT8:
	case ID_MACRO_EDIT9:
	case ID_MACRO_EDIT10:
	case ID_MACRO_EDIT11:
	case ID_MACRO_EDIT12:
		macro_edit(wmId - ID_MACRO_EDIT1);
		macro_update_menu(s_hMenuMacros);
		break;

	case ID_FREQ_DLG:
		if (trx_is_sending(trx))
			return 0;
		cat_freqdlg();
		cat_update_menu(s_hMenuCAT);
		break;

	case ID_MACRO_DEFAULTS:
		macro_load_defaults();
		macro_update_menu(s_hMenuMacros);
		break;

	case ID_STNINFO_EDIT:
		stninfo_edit();
		dxinfo_init(&s_DxInfo, &g_StnInfo);
		break;

	case ID_CHANNEL_QSOEDIT:
		qsodata_edit(trx->pQso);
		UpdateMenuChannels();
		break;

	case ID_LOGGING:
	{
		log_to_file_activate(&trx->log, trx->log.hFile == 0, s_iChannelActive);
		UpdateMenuChannels();
		break;
	}

	default:
		return DefWindowProc(hWnd, WM_COMMAND, wParam, lParam);
	}
	return 0;
}

/*
#if defined( FOR_PocketPC )
// ::GetSystemMetrics( SM_CYMENU ) returns 23, which is too small
// SM_CYMENUSIZE is not defined for Windows CE 3.0 and newer
// 26 from Shell sample for eVT; also from p. 776 of Boling 2nd Edition, and
//  16 Aug 2000 contribution from Gary Peluso to thread called "Full Size PocketPC Dialogs"
//  in microsoft.public.windowsce.app.development
// 15 Aug 03 contribution from Tim Wilson to thread called "menu height?"
//  in microsoft.public.pocketpc.developer suggested using SystemInformation, but
//  BZ found that SystemInformation is part of .NET
const g_kiMenuHeight = 26;
#elif defined( FOR_Smartphone)
// 24 seems to be the right value (BZ guestimate) 25 Mar 04 (4.0.0.59)
const g_kiMenuHeight = 24;
#endif

// 13 Feb 05 (7.7.0.21)
// use ToolBar
// See 20-24 Feb 04 called "wmsstv_sh_create_menubar() without a resource file" in
//  microsoft.public.pocketpc.developer. In particular, see 20 Feb 04
//  contribution from Almond Stowger for ideas adapated here. Also, a
//  19 Feb 04 contribution from Eddy Escardo says:
//      SHCreateMenuBar does not currently support programatically
//      generated HMENUs, as the SHCMBF_HMENU flag just means that
//      nToolBarId will represent the ID of a menu in a compiled
//      resource module, not an actual HMENU that you can pass to
//      the SHCreateMenuBar call (as you've probably figured out by now).
// 13 Feb 05
// Adapted from 19 April 2001 contribution by Alex Blekhman to thread
//  called "Toolbar help please" in comp.os.ms-windows.programmer.win32
    DWORD dwStyle = CCS_NODIVIDER | CCS_NOPARENTALIGN | CCS_NORESIZE |
        TBSTYLE_FLAT | TBSTYLE_LIST | WS_CHILD | WS_VISIBLE;
	ASSERT( m_nID != 0 );   // Should be set by initInternal
    VERIFY(PFInitCCCommandBar());
    m_hWnd = CreateWindowEx(
            0,                  // DWORD dwExStyle
            TOOLBARCLASSNAME,   // LPCTSTR lpClassName
            NULL,               // LPCTSTR lpWindowName
            dwStyle,            // DWORD dwStyle
            ClsPFDialogBox::Gap(),
            0,
        // BZ added WS_BORDER to styles (to make edges visible), then experimented
        //  with x and width. Multiplier needed on right for symmetry depended on
        //  whether CS_NORESIZE was included in styles
        //      5 with CS_NORESIZE
        //      7 without CS_NORESIZE
        //  TODO: Why?
	::GetSystemMetrics( SM_CXSCREEN ) - (ClsPFDialogBox::Gap() * 5),
        g_kiMenuHeight,
        m_hWndParent,
        reinterpret_cast<HMENU>(m_nID),  //
		HMENU hMenu
        m_hInstance,        // HINSTANCE hInstance
		NULL);              // LPVOID lpParam
    ASSERT( IsWindow() );
    ASSERT( pMenu != NULL );

    m_sClassName = TOOLBARCLASSNAME;    // keep Validate happy
    IGNORE_RETURN( PFWSendMessage( TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON ), 0 ) );
    m_bIsToolBar = TRUE;
    VERIFY( BuildFromStruct( pMenu ) );
*/

#ifdef _WIN32_WCE
static TBBUTTON tbButtonsRX[] = {
    {1,	ID_STARTTX, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0, 0, -1},
    {0, 0,          TBSTATE_ENABLED, TBSTYLE_SEP,    0, 0, 0,  0}
};
static TBBUTTON tbButtonsTX[] = {
    {0,	ID_STOPTX,  TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0, 0, -1},
    {0, 0,          TBSTATE_ENABLED, TBSTYLE_SEP,    0, 0, 0,  0}
};
static TBBUTTON tbButtonsTXend[] = {
    {2,	ID_KILLTX,  TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0, 0, -1},
    {0, 0,          TBSTATE_ENABLED, TBSTYLE_SEP,    0, 0, 0,  0}
};
#endif /* _WIN32_WCE */

static void CreateMainMenuBar(HWND hWnd, TBBUTTON *aButtons, int nButtons)
{
	HMENU		hMenuSetup   = 0;
	int			nEnabledOnRX = (s_iTXMode == 0) ? MF_ENABLED : MF_GRAYED;
	const int	nMenuBarID	 =
#ifdef WIN32_PLATFORM_PSPC
					s_bIsSmartPhone ? IDR_MB_SPHONE : IDR_MB_POCKETPC;
#else
					IDR_MB_HPC;
#endif /* WIN32_PLATFORM_PSPC */

#ifdef WIN32_PLATFORM_PSPC
	SHMENUBARINFO mbi;
#endif /* WIN32_PLATFORM_PSPC */

#ifdef _WIN32_WCE
	if (s_bIsSmartPhone) {
		s_hMenuTools = CreatePopupMenu();
		s_hMenuCAT	 = CreatePopupMenu();
	}

#ifdef WIN32_PLATFORM_PSPC
	memset(&mbi, 0, sizeof(SHMENUBARINFO));
	mbi.cbSize     = sizeof(SHMENUBARINFO);
	mbi.hwndParent = hWnd;
	mbi.hInstRes   = g_hInst;
	mbi.nToolBarId = nMenuBarID;
    if (!wmsstv_sh_create_menubar(&mbi)) {
#ifdef _DEBUG
		MessageBox(hWnd, L"SHCreateMenuBar Failed - type 1", L"Error", MB_OK);
#endif /* _DEBUG */
    } else {
		s_hWndCommandBar = mbi.hwndMB;
		if (! s_bIsSmartPhone) {
			s_hMenuTools	 = SHGetSubMenu(s_hWndCommandBar, IDM_MAIN_MENUITEM2);
			s_hMenuCAT       = SHGetSubMenu(s_hWndCommandBar, IDM_MAIN_MENUITEM5);
		}
		s_hMenuChannels  = SHGetSubMenu(s_hWndCommandBar, IDM_MAIN_MENUITEM3);
		s_hMenuMacros    = SHGetSubMenu(s_hWndCommandBar, IDM_MAIN_MENUITEM4);
		s_hMenuModem	 = SHGetSubMenu(s_hWndCommandBar, IDM_MAIN_MENUITEM6);
#ifdef _DEBUG
		if (s_hMenuTools == 0)
			MessageBox(hWnd, L"Menu Tools handler not acquired - type1", L"Error", MB_OK);
		if (s_hMenuChannels == 0)
			MessageBox(hWnd, L"Menu Channels handler not acquired - type1", L"Error", MB_OK);
		if (s_hMenuMacros == 0)
			MessageBox(hWnd, L"Menu Macros handler not acquired - type1", L"Error", MB_OK);
		if (s_hMenuCAT == 0)
			MessageBox(hWnd, L"CAT Macros handler not acquired - type1", L"Error", MB_OK);
#endif /* _DEBUG */
	}

    if (s_hWndCommandBar == 0 || s_hMenuTools == 0 || s_hMenuChannels == 0 || s_hMenuMacros == 0 || s_hMenuCAT == 0) {
		// try another run
		memset(&mbi, 0, sizeof(SHMENUBARINFO));
		mbi.cbSize     = sizeof(SHMENUBARINFO);
		mbi.hwndParent = hWnd;
		mbi.hInstRes   = g_hInst;
		mbi.nToolBarId = nMenuBarID;
		mbi.dwFlags	   = SHCMBF_HMENU;
		if (!wmsstv_sh_create_menubar(&mbi)) {
#ifdef _DEBUG
			MessageBox(hWnd, L"SHCreateMenuBar Failed - type 2", L"Error", MB_OK);
#endif /* _DEBUG */
		} else {
			s_hWndCommandBar = mbi.hwndMB;
			HMENU hMenu		 = SHGetMenu(s_hWndCommandBar);
			if (s_bIsSmartPhone) {
				s_hMenuChannels  = GetSubMenu(hMenu, 1);
				s_hMenuMacros    = GetSubMenu(hMenu, 2);
			} else {
				s_hMenuTools	 = GetSubMenu(hMenu, 1);
				s_hMenuChannels  = GetSubMenu(hMenu, 2);
				s_hMenuModem	 = GetSubMenu(hMenu, 3);
				s_hMenuMacros    = GetSubMenu(hMenu, 4);
				s_hMenuCAT       = GetSubMenu(hMenu, 5);
			}
#ifdef _DEBUG
			if (s_hMenuTools == 0)
				MessageBox(hWnd, L"Menu Tools handler not acquired - type2", L"Error", MB_OK);
			if (s_hMenuChannels == 0)
				MessageBox(hWnd, L"Menu Channels handler not acquired - type2", L"Error", MB_OK);
			if (s_hMenuMacros == 0)
				MessageBox(hWnd, L"Menu Macros handler not acquired - type2", L"Error", MB_OK);
			if (s_hMenuCAT == 0)
				MessageBox(hWnd, L"CAT Macros handler not acquired - type2", L"Error", MB_OK);
#endif /* _DEBUG */
		}
	}
#endif /* WIN32_PLATFORM_PSPC */

	if (s_hWndCommandBar == 0 || s_hMenuTools == 0 || s_hMenuChannels == 0 || s_hMenuMacros == 0 || s_hMenuCAT == 0) {
		HMENU hMenu		 = 0;
		s_hWndCommandBar = CommandBar_Create(g_hInst, hWnd, 101010);
		if (s_hWndCommandBar == 0) {
#ifdef _DEBUG
			MessageBox(hWnd, L"CommandBar_Create Failed - type 3", L"Error", MB_OK);
#endif /* _DEBUG */
		} else {
#ifdef WIN32_PLATFORM_PSPC
			memset(&mbi, 0, sizeof(SHMENUBARINFO));
			mbi.cbSize     = sizeof(SHMENUBARINFO);
			mbi.hwndParent = hWnd;
			mbi.hInstRes   = g_hInst;
			mbi.dwFlags	   = SHCMBF_EMPTYBAR;
			if (! wmsstv_sh_create_menubar(&mbi))
#ifdef _DEBUG
				MessageBox(hWnd, L"SHCMBF_EMPTYBAR Failed - type 3", L"Error", MB_OK);
#endif /* _DEBUG */
#endif /* WIN32_PLATFORM_PSPC */
			CommandBar_InsertMenubar(s_hWndCommandBar, g_hInst, nMenuBarID, 0);
			hMenu			 = CommandBar_GetMenu(s_hWndCommandBar, 0);
			if (s_bIsSmartPhone) {
				s_hMenuChannels  = GetSubMenu(hMenu, 0);
				s_hMenuMacros    = GetSubMenu(hMenu, 1);
			} else {
				s_hMenuTools	 = GetSubMenu(hMenu, 0);
				s_hMenuChannels  = GetSubMenu(hMenu, 1);
				s_hMenuModem	 = GetSubMenu(hMenu, 2);
				s_hMenuMacros    = GetSubMenu(hMenu, 3);
				s_hMenuCAT       = GetSubMenu(hMenu, 4);
			}
#ifdef _DEBUG
			if (s_hMenuTools == 0)
				MessageBox(hWnd, L"Menu Tools handler not acquired - type3", L"Error", MB_OK);
			if (s_hMenuChannels == 0)
				MessageBox(hWnd, L"Menu Channels handler not acquired - type3", L"Error", MB_OK);
			if (s_hMenuMacros == 0)
				MessageBox(hWnd, L"Menu Macros handler not acquired - type3", L"Error", MB_OK);
			if (s_hMenuCAT == 0)
				MessageBox(hWnd, L"Menu CAT handler not acquired - type3", L"Error", MB_OK);
#endif /* _DEBUG */
		}
	}

#ifdef _DEBUG
	if (s_hWndCommandBar == 0 || s_hMenuTools == 0 || s_hMenuChannels == 0 || s_hMenuMacros == 0 || s_hMenuCAT == 0)
		MessageBox(hWnd, L"Menu creation failed", L"Error", MB_OK);
#endif /* _DEBUG */

	DeleteMenu(s_hMenuMacros,	0, MF_BYPOSITION);
	DeleteMenu(s_hMenuCAT,		0, MF_BYPOSITION);

/*
	SendMessage(s_hWndCommandBar, TB_DELETEBUTTON, 0, 0);

    HMENU s_hMenuTools = SHGetSubMenu(s_hWndCommandBar, IDM_MAIN_MENUITEM2);

	TBBUTTON tbButton;
	memset(&tbButton, 0, sizeof(TBBUTTON));
	tbButton.iBitmap   = I_IMAGENONE;
	tbButton.idCommand = 0x6969;
	tbButton.fsState   = TBSTATE_ENABLED;
	tbButton.fsStyle   = TBSTYLE_DROPDOWN | TBSTYLE_AUTOSIZE | 0x80;
	tbButton.dwData    = (DWORD)s_hMenuWaterfallZoom;
	tbButton.iString   = (int)_T("FFT");
	CommandBar_InsertButton(s_hWndCommandBar, 0, &tbButton);
	tbButton.idCommand = 0x6970;
	tbButton.dwData    = (DWORD)s_hMenuTools;
	tbButton.iString   = (int)_T("Tools");
	CommandBar_InsertButton(s_hWndCommandBar, 1, &tbButton);
	tbButton.idCommand = 0x6971;
	tbButton.dwData    = (DWORD)s_hMenuChannels;
	tbButton.iString   = (int)_T("Channels");
	CommandBar_InsertButton(s_hWndCommandBar, 2, &tbButton);
*/
	if (s_hWndCommandBar) {
		HMENU hTop = CommandBar_GetMenu(s_hWndCommandBar, 0);
		if (hTop) {
			static const wmsstv_str_id_t ppc_ids[4] = {
				STR_MENU_TOOLS_SHORT, STR_MENU_CHANNELS_SHORT, STR_MENU_MODEM_SHORT, STR_MENU_MACROS_SHORT
			};
			static const wmsstv_str_id_t sph_ids[2] = {
				STR_MENU_TOOLS_SHORT, STR_MENU_MACROS_SHORT
			};
			const wmsstv_str_id_t *ids = s_bIsSmartPhone ? sph_ids : ppc_ids;
			int cnt = s_bIsSmartPhone ? 2 : 4, ti;
			for (ti = 0; ti < cnt; ++ti) {
				MENUITEMINFOW mii;
				memset(&mii, 0, sizeof(mii));
				mii.cbSize = sizeof(mii);
				mii.fMask = MIIM_TYPE;
				mii.fType = MFT_STRING;
				mii.dwTypeData = (LPWSTR)((s_bIsSmartPhone && ti == 1 && s_bSstvWorkspace)
					? L"SSTV" : wmsstv_tr(ids[ti]));
				SetMenuItemInfoW(hTop, ti, TRUE, &mii);
			}
			CommandBar_DrawMenuBar(s_hWndCommandBar, 0);
		}
#ifdef TB_SETBUTTONINFO
		else {
			TBBUTTONINFO tbi;
			memset(&tbi, 0, sizeof(tbi));
			tbi.cbSize = sizeof(tbi);
			tbi.dwMask = TBIF_TEXT;
			if (s_bIsSmartPhone) {
				tbi.pszText = (LPTSTR)wmsstv_tr(STR_MENU_TOOLS_SHORT);
				SendMessage(s_hWndCommandBar, TB_SETBUTTONINFO, IDM_MAIN_MENUITEM3, (LPARAM)&tbi);
				tbi.pszText = (LPTSTR)(s_bSstvWorkspace ? L"SSTV" : wmsstv_tr(STR_MENU_MACROS_SHORT));
				SendMessage(s_hWndCommandBar, TB_SETBUTTONINFO, IDM_MAIN_MENUITEM4, (LPARAM)&tbi);
			} else {
				tbi.pszText = (LPTSTR)wmsstv_tr(STR_MENU_TOOLS_SHORT);
				SendMessage(s_hWndCommandBar, TB_SETBUTTONINFO, IDM_MAIN_MENUITEM2, (LPARAM)&tbi);
				tbi.pszText = (LPTSTR)wmsstv_tr(STR_MENU_CHANNELS_SHORT);
				SendMessage(s_hWndCommandBar, TB_SETBUTTONINFO, IDM_MAIN_MENUITEM3, (LPARAM)&tbi);
				tbi.pszText = (LPTSTR)wmsstv_tr(STR_MENU_MODEM_SHORT);
				SendMessage(s_hWndCommandBar, TB_SETBUTTONINFO, IDM_MAIN_MENUITEM6, (LPARAM)&tbi);
				tbi.pszText = (LPTSTR)wmsstv_tr(STR_MENU_MACROS_SHORT);
				SendMessage(s_hWndCommandBar, TB_SETBUTTONINFO, IDM_MAIN_MENUITEM4, (LPARAM)&tbi);
			}
		}
#endif
	}
#else /*  _WIN32_WCE */
	{
		HMENU hMenu	= GetMenu(hWnd);
		if (hMenu == 0) {
			hMenu = CreateMenu();
			AppendMenuW(hMenu, MF_POPUP | MF_ENABLED, (UINT_PTR)s_hMenuTools,	wmsstv_tr(STR_MENU_TOOLS));
			AppendMenuW(hMenu, MF_POPUP | MF_ENABLED, (UINT_PTR)s_hMenuSstv,	wmsstv_tr(STR_MENU_SSTV));
			AppendMenuW(hMenu, MF_POPUP | MF_ENABLED, (UINT_PTR)s_hMenuChannels,wmsstv_tr(STR_MENU_CHANNELS));
			AppendMenuW(hMenu, MF_POPUP | MF_ENABLED, (UINT_PTR)s_hMenuModem,	wmsstv_tr(STR_MENU_MODEM));
			AppendMenuW(hMenu, MF_POPUP | MF_ENABLED, (UINT_PTR)s_hMenuMacros,	wmsstv_tr(STR_MENU_MACROS));
			AppendMenuW(hMenu, MF_POPUP | MF_ENABLED, (UINT_PTR)s_hMenuCAT,  	wmsstv_tr(STR_MENU_CAT));
			SetMenu(hWnd, hMenu);
		} else {
			ModifyMenuW(hMenu, 0, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)s_hMenuTools,    wmsstv_tr(STR_MENU_TOOLS));
			ModifyMenuW(hMenu, 1, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)s_hMenuSstv,     wmsstv_tr(STR_MENU_SSTV));
			ModifyMenuW(hMenu, 2, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)s_hMenuChannels, wmsstv_tr(STR_MENU_CHANNELS));
			ModifyMenuW(hMenu, 3, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)s_hMenuModem,    wmsstv_tr(STR_MENU_MODEM));
			ModifyMenuW(hMenu, 4, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)s_hMenuMacros,   wmsstv_tr(STR_MENU_MACROS));
			ModifyMenuW(hMenu, 5, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)s_hMenuCAT,      wmsstv_tr(STR_MENU_CAT));
			DrawMenuBar(hWnd);
		}
	}
#endif /* _WIN32_WCE */

	for (int i = 0; i < 30; ++ i)
		if (! DeleteMenu(s_hMenuTools, 0, MF_BYPOSITION))
			break;

#ifdef _WIN32_WCE
	s_hMenuSstv = CreatePopupMenu();
	PopulateSstvMenu(s_hMenuSstv);
	AppendMenuW(s_hMenuTools, MF_POPUP | MF_ENABLED, (UINT_PTR)s_hMenuSstv, wmsstv_tr(STR_MENU_SSTV));
	AppendMenuW(s_hMenuTools, MF_ENABLED | MF_SEPARATOR, 0, 0);
#else
	PopulateSstvMenu(s_hMenuSstv);
#endif

	s_hMenuWaterfallZoom = CreatePopupMenu();
	AppendMenuW(s_hMenuWaterfallZoom, nEnabledOnRX | MF_STRING, ID_FFTSIZE_025, L"/&4");
	AppendMenuW(s_hMenuWaterfallZoom, nEnabledOnRX | MF_STRING, ID_FFTSIZE_05,  L"/&2");
	AppendMenuW(s_hMenuWaterfallZoom, nEnabledOnRX | MF_STRING, ID_FFTSIZE_0,   wmsstv_tr(STR_WF_NORMAL));
	AppendMenuW(s_hMenuWaterfallZoom, nEnabledOnRX | MF_STRING, ID_FFTSIZE_1,   L"x&2");
	AppendMenuW(s_hMenuWaterfallZoom, nEnabledOnRX | MF_STRING, ID_FFTSIZE_2,   L"x&4");

	s_hMenuWaterfallSpeed = CreatePopupMenu();
	AppendMenuW(s_hMenuWaterfallSpeed, nEnabledOnRX | MF_STRING, ID_WATERFALL_SPEED_HALF,   wmsstv_tr(STR_WF_HALF));
	AppendMenuW(s_hMenuWaterfallSpeed, nEnabledOnRX | MF_STRING, ID_WATERFALL_SPEED_NORMAL, wmsstv_tr(STR_WF_NORMAL));
	AppendMenuW(s_hMenuWaterfallSpeed, nEnabledOnRX | MF_STRING, ID_WATERFALL_SPEED_DOUBLE, L"x&2");
	AppendMenuW(s_hMenuWaterfallSpeed, nEnabledOnRX | MF_STRING, ID_WATERFALL_SPEED_TRIPLE, L"x&3");
	AppendMenuW(s_hMenuWaterfallSpeed, nEnabledOnRX | MF_STRING, ID_WATERFALL_SPEED_4,      L"x&4");

	s_hMenuWaterfallDirection = CreatePopupMenu();
	AppendMenuW(s_hMenuWaterfallDirection, nEnabledOnRX | MF_STRING, ID_WATERFALL_DIRECTION_VERT_UP,    wmsstv_tr(STR_WF_UP));
	AppendMenuW(s_hMenuWaterfallDirection, nEnabledOnRX | MF_STRING, ID_WATERFALL_DIRECTION_VERT_DOWN,  wmsstv_tr(STR_WF_DOWN));
	AppendMenuW(s_hMenuWaterfallDirection, nEnabledOnRX | MF_STRING, ID_WATERFALL_DIRECTION_HORZ_LEFT,  wmsstv_tr(STR_WF_LEFT));
	AppendMenuW(s_hMenuWaterfallDirection, nEnabledOnRX | MF_STRING, ID_WATERFALL_DIRECTION_HORZ_RIGHT, wmsstv_tr(STR_WF_RIGHT));

	s_hMenuWaterfall = CreatePopupMenu();
	AppendMenuW(s_hMenuWaterfall, MF_POPUP | nEnabledOnRX, (UINT_PTR)s_hMenuWaterfallZoom,      wmsstv_tr(STR_WF_ZOOM));
	AppendMenuW(s_hMenuWaterfall, MF_POPUP | nEnabledOnRX, (UINT_PTR)s_hMenuWaterfallSpeed,     wmsstv_tr(STR_WF_SPEED));
	AppendMenuW(s_hMenuWaterfall, MF_POPUP | nEnabledOnRX, (UINT_PTR)s_hMenuWaterfallDirection, wmsstv_tr(STR_WF_DIRECTION));
	AppendMenuW(s_hMenuWaterfall, nEnabledOnRX | MF_STRING, ID_WFTHRESHOLD,   wmsstv_tr(STR_WF_THRESHOLD));
	AppendMenuW(s_hMenuWaterfall, nEnabledOnRX | MF_STRING, ID_WFRANGE,       wmsstv_tr(STR_WF_RANGE));
	AppendMenuW(s_hMenuWaterfall, nEnabledOnRX | MF_STRING, ID_WATERFALL_AVC, wmsstv_tr(STR_WF_AVC));

	hMenuSetup = CreatePopupMenu();
	AppendMenuW(hMenuSetup, nEnabledOnRX | MF_STRING, ID_STNINFO_EDIT,     wmsstv_tr(STR_SETUP_STATION_INFO));
	AppendMenuW(hMenuSetup, nEnabledOnRX | MF_STRING, ID_TRXCTRL_SETUP,    wmsstv_tr(STR_SETUP_TRX_CTRL));
	AppendMenuW(hMenuSetup, nEnabledOnRX | MF_STRING, ID_SAMPLERATE_SETUP, wmsstv_tr(STR_SETUP_SAMPLE_RATE));
	AppendMenuW(hMenuSetup, nEnabledOnRX | MF_STRING, ID_TXBUFFERS,        wmsstv_tr(STR_SETUP_TX_BUFFERS));
	AppendMenuW(hMenuSetup, nEnabledOnRX | MF_STRING, ID_RXHISTORYLEN,     wmsstv_tr(STR_SETUP_SOUND_HISTORY));

	s_hMenuLang = CreatePopupMenu();
	PopulateLanguageMenu(s_hMenuLang);

	AppendMenuW(s_hMenuTools, nEnabledOnRX | MF_STRING, ID_STARTTX, wmsstv_tr(STR_TOOLS_SEND));
	AppendMenuW(s_hMenuTools, ((s_iTXMode == 1) ? MF_ENABLED : MF_GRAYED) | MF_STRING, ID_STOPTX, wmsstv_tr(STR_TOOLS_TX_STOP));
	AppendMenuW(s_hMenuTools, ((s_iTXMode != 0) ? MF_ENABLED : MF_GRAYED) | MF_STRING, ID_KILLTX, wmsstv_tr(STR_TOOLS_TX_KILL));
	AppendMenuW(s_hMenuTools, nEnabledOnRX | MF_STRING, ID_TUNESTART,   wmsstv_tr(STR_TOOLS_TUNE));
	AppendMenuW(s_hMenuTools, nEnabledOnRX | MF_STRING, ID_SND_REPLAY,  wmsstv_tr(STR_TOOLS_REPLAY));
	AppendMenuW(s_hMenuTools, MF_ENABLED   | MF_SEPARATOR, 0, 0);
	AppendMenuW(s_hMenuTools, MF_POPUP     | nEnabledOnRX, (UINT_PTR)hMenuSetup,       wmsstv_tr(STR_TOOLS_SETUP));
	AppendMenuW(s_hMenuTools, MF_POPUP     | nEnabledOnRX, (UINT_PTR)s_hMenuWaterfall, wmsstv_tr(STR_TOOLS_WATERFALL));
	AppendMenuW(s_hMenuTools, MF_ENABLED   | MF_STRING, ID_TXVOLUME,    wmsstv_tr(STR_TOOLS_TX_VOLUME));
	AppendMenuW(s_hMenuTools, MF_ENABLED   | MF_SEPARATOR, 0, 0);
	AppendMenuW(s_hMenuTools, MF_ENABLED   | MF_STRING, ID_TOOLS_DSP_BENCH, wmsstv_tr(STR_TOOLS_DSP_ACCEL));
	AppendMenuW(s_hMenuTools, MF_POPUP     | MF_ENABLED, (UINT_PTR)s_hMenuLang, wmsstv_tr(STR_TOOLS_LANGUAGE));
	AppendMenuW(s_hMenuTools, nEnabledOnRX | MF_STRING, ID_TOOLS_ABOUT, wmsstv_tr(STR_TOOLS_ABOUT));
	AppendMenuW(s_hMenuTools, nEnabledOnRX | MF_STRING, ID_TOOLS_EXIT,  wmsstv_tr(STR_TOOLS_EXIT));

#ifdef _WIN32_WCE
	if (! s_bIsSmartPhone) {
		CommandBar_AddBitmap(s_hWndCommandBar, g_hInst, IDB_MENUBAR, 3, 0, 0);
		CommandBar_AddButtons(s_hWndCommandBar, nButtons, aButtons);
	}
#ifndef WIN32_PLATFORM_PSPC
	CommandBar_AddAdornments(s_hWndCommandBar, 0, 0);
#endif /* WIN32_PLATFORM_PSPC */
#endif /* _WIN32_WCE */
}

extern "C" void UpdateMainMenuBar(int nState)
{
	TBBUTTON *aButtons = 0;
	int       nButtons = 0;
#ifdef _WIN32_WCE
	if (nState == 0)
		aButtons = tbButtonsRX;
	else if(nState == 1)
		aButtons = tbButtonsTX;
	else
		aButtons = tbButtonsTXend;
	nButtons = 1;
#endif /* _WIN32_WCE */

	if (! s_bEnableMenuUpdate)
		return;

 	s_iTXMode = nState;

#ifdef _WIN32_WCE
    CommandBar_Destroy(s_hWndCommandBar);
	DestroyMenu(s_hMenuTools);
	DestroyMenu(s_hMenuChannels);
	DestroyMenu(s_hMenuMacros);
	DestroyMenu(s_hMenuCAT);
	s_hWndCommandBar = 0;
	s_hMenuTools	 = 0;
	s_hMenuChannels  = 0;
	s_hMenuMacros    = 0;
	s_hMenuCAT       = 0;
#endif /* _WIN32_WCE */

	CreateMainMenuBar(s_hWndMain, aButtons, nButtons);
	if (s_bIsSmartPhone && s_bSstvWorkspace && s_hMenuMacros) {
		PopulateSstvMenu(s_hMenuMacros);
	} else {
		macro_update_menu(s_hMenuMacros);
	}
	cat_update_menu(s_hMenuCAT);
	waterfall_update_menu(&s_Waterfall, s_hMenuWaterfall);
	UpdateMenuChannels();

#ifndef _WIN32_WCE
	{
		TBBUTTON btn;
		memset(&btn, 0, sizeof(btn));
		if (nState == 0) {
			btn.iBitmap   = 1;
			btn.idCommand = ID_STARTTX;
		} else if (nState == 1) {
			btn.iBitmap   = 0;
			btn.idCommand = ID_STOPTX;
		} else {
			btn.iBitmap   = 2;
			btn.idCommand = ID_KILLTX;
		}
		btn.fsState   = TBSTATE_ENABLED; 
		btn.fsStyle   = TBSTYLE_BUTTON;
		SendMessage(s_hWndToolbar, TB_DELETEBUTTON, 0, 0);
		SendMessage(s_hWndToolbar, TB_ADDBUTTONS, 1, (LPARAM)&btn);
	}
#endif /* _WIN32_WCE */
}

LRESULT	OnMainWindowCreate(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	// When the main window is created using CW_USEDEFAULT the height of the menubar (if one
	// is created is not taken into account). So we resize the window after creating it.
	RECT	rect, rectWnd;

    // Start by initializing the common control libraries
	// Menu needs it to work correctly.
	INITCOMMONCONTROLSEX icc;
	icc.dwSize = sizeof(INITCOMMONCONTROLSEX);
	icc.dwICC  = ICC_BAR_CLASSES | ICC_TAB_CLASSES;
    InitCommonControlsEx(&icc);

#ifdef _WIN32_WCE
	CreateMainMenuBar(hWnd, tbButtonsRX, 1);
#ifdef WIN32_PLATFORM_PSPC
	GetWindowRect(hWnd, &rect);
	if (! s_bIsSmartPhone)
		rect.bottom -= MENU_HEIGHT;
	//FIXME hide title
//	rect.top     = 0;
	MoveWindow(hWnd, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, FALSE);
#endif /* WIN32_PLATFORM_PSPC */
#else /* _WIN32_WCE */
	// desktop
	CreateMainMenuBar(hWnd, 0, 0);
	GetWindowRect(s_hWndMain, &rectWnd);
	GetClientRect(s_hWndMain, &rect);
	MoveWindow(s_hWndMain, rectWnd.left, rectWnd.top,
		400 + rectWnd.right - rectWnd.left - rect.right,
		520 - MENU_HEIGHT + rectWnd.bottom - rectWnd.top - rect.bottom, FALSE);
	GetWindowRect(s_hWndMain, &rect);
#endif /* _WIN32_WCE */

  	s_aChannels[0] = trx_new();
	trx_load(s_aChannels[0]);
	trx_create(s_aChannels[0], hWnd, g_hInst, &s_SndModem);
	s_aChannels[0]->nChannelID = 0;
	s_iChannelActive = 0;
	trx_initmodem(s_aChannels[0]);

#ifndef _WIN32_WCE
	{
		TBBUTTON btn;
		memset(&btn, 0, sizeof(btn));
		btn.iBitmap   = 0; 
		btn.idCommand = ID_STARTTX; 
		btn.fsState   = TBSTATE_ENABLED; 
		btn.fsStyle   = TBSTYLE_BUTTON;
		s_hWndToolbar = CreateToolbarEx(hWnd, WS_CHILD | WS_VISIBLE /* | TBSTYLE_FLAT */, ID_MAIN_TOOLBAR, 3, g_hInst, IDB_TOOLBAR, 
			(LPCTBBUTTON)&btn, 1, 0, 0, 16, 16, sizeof(TBBUTTON));
	}
#endif /* _WIN32_WCE */

	SetTimer(hWnd, 2, 5000, 0);

	return 0;
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
#ifdef _WIN32_WCE
#ifdef WIN32_PLATFORM_PSPC
	static SHACTIVATEINFO sai;
#endif /* WIN32_PLATFORM_PSPC */
#else /* _WIN32_WCE */
	MSG msg;
	msg.hwnd = hWnd;
	msg.message = message;
	msg.wParam = wParam;
	msg.lParam = lParam;
	::sliderpopup_pretranslate_message(&s_SliderPopup, &msg);
#endif /* _WIN32_WCE */

	Trx *trx	  = (s_iChannelActive == -1) ? 0 : s_aChannels[s_iChannelActive];
	BOOL bSending = (s_iChannelActive == -1) ? false : trx_is_sending(trx);

	switch (message) 
	{
	case MM_WIM_OPEN:
		if (! s_SndModem.bSampleRateCalibration)
			UpdateMainMenuBar(0);
		s_bEnableMenuUpdate = TRUE;
		break;
	case MM_WIM_DATA:
		sndmodem_wim_data(&s_SndModem);
		break;
	case MM_WIM_CLOSE:
		sndmodem_wim_close(&s_SndModem);
		break;
	case MM_WOM_OPEN:
		if (! s_SndModem.bSampleRateCalibration)
			UpdateMainMenuBar(1);
		break;
	case MM_WOM_DONE:
		sndmodem_wom_done(&s_SndModem);
		break;
	case MM_WOM_CLOSE:
		sndmodem_wom_close(&s_SndModem);
		break;
	case WM_COMMAND:
		return OnCommand(hWnd, wParam, lParam);
	case WM_CREATE:
		wmsstv_dsp_loader_init();
#ifdef _WIN32_WCE
#ifdef WIN32_PLATFORM_PSPC
		memset(&sai, 0, sizeof(SHACTIVATEINFO));
		sai.cbSize = sizeof(SHACTIVATEINFO);
#endif /* WIN32_PLATFORM_PSPC */
#endif /* _WIN32_WCE */
		return OnMainWindowCreate(hWnd, message, wParam, lParam);
	case WM_USER_WAKEUP:
		wmsstv_diag_logf("power", "WM_USER_WAKEUP workspace=%s", s_bSstvWorkspace ? "sstv" : "digi");
		if (s_bSstvWorkspace) {
			if (s_pSstvView) sstv_view_on_wakeup(s_pSstvView);
			break;
		}
		if (bSending) {
			trx->stopflag = TRUE;
			trx->state    = TRX_STATE_TXFLUSH;
			sndmodem_stop_playing(&s_SndModem);
		} else
			sndmodem_stop_recording(&s_SndModem, FALSE);
		sndmodem_start_recording(&s_SndModem);
		break;
	case WM_ACTIVATE:
#ifdef _WIN32_WCE
#ifdef WIN32_PLATFORM_PSPC
		wmsstv_sh_handle_wm_activate(hWnd, wParam, lParam, &sai, 0);
#endif /* WIN32_PLATFORM_PSPC */
#endif /* _WIN32_WCE */
		break;
#ifdef WM_HIBERNATE
	case WM_HIBERNATE:
		wmsstv_diag_logf("power", "WM_HIBERNATE");
		if (s_pSstvView) sstv_view_on_hibernate(s_pSstvView);
		return 0;
#endif
	case WM_CLOSE:
		int i;
		if (!s_bSstvWorkspace && trx_is_sending(trx))
			return 0;
		if (s_pSstvView)
			sstv_view_stop_audio(s_pSstvView);
		wmsstv_power_lock_release();
		trx_store(trx);
		macro_store();
		stninfo_store();
		waterfall_store(&s_Waterfall);
		trxctrl_store(&g_TrxCtrl);
		sndmodem_destroy(&s_SndModem);
		trxctrl_destroy(&g_TrxCtrl);
#ifdef _WIN32_WCE
		CommandBar_Destroy(s_hWndCommandBar);
#endif /* _WIN32_WCE */
		DestroyWindow(s_hWndMain);
		break;
	case WM_DESTROY:
		if (s_pSstvView) {
			sstv_view_destroy(s_pSstvView);
			s_pSstvView = NULL;
		}
		wmsstv_power_lock_release();
		for (i = 0; i < CHANNELS_MAX; ++ i) {
			if (s_aChannels[i] == 0)
				continue;
			trx_free(s_aChannels[i]);
			s_aChannels[i] = 0;
		}
		waterfall_destroy(&s_Waterfall);
		s_iChannelActive = -1;
		wmsstv_dsp_shutdown();
		wmsstv_i18n_shutdown();
		wmsstv_sh_shutdown();
		wmsstv_diag_logf("exit", "clean shutdown");
		wmsstv_diag_end();
		if (s_hSingleMutex != NULL) {
			CloseHandle(s_hSingleMutex);
			s_hSingleMutex = NULL;
		}
        PostQuitMessage(0);
        break;
	case WM_SIZE:
		  DoLayout();
		  break;
	case WM_ERASEBKGND:
		// ignore background erasing
		return TRUE;
	case WM_SETTINGCHANGE:
#ifdef _WIN32_WCE
#ifdef WIN32_PLATFORM_PSPC
		wmsstv_sh_handle_wm_setting_change(hWnd, wParam, lParam, &sai);
		if (wParam == SPI_SETSIPINFO || wParam == SETTINGCHANGE_RESET) {
			DoLayout();
		}
#endif /* WIN32_PLATFORM_PSPC */
#endif /* _WIN32_WCE */
		break;
	case WM_TIMER:
	{
		if (wParam == 1) {
			// AutoCQ start
			int iMacro = s_SndModem.nAutoCQMacro;
			sndmodem_kill_autocq(&s_SndModem);
			if (iMacro != -1)
				macro_send(trx, iMacro);
			break;
		}
		if (wParam == 99 && s_bGuiCapture) {
			wchar_t p1[MAX_PATH], p2[MAX_PATH], plog[MAX_PATH];
			int ok_feed = 0, ok_p1 = 0, ok_p2 = 1;
			FILE *fp;
			KillTimer(hWnd, 99);
			CreateDirectoryW(s_guiCapDir, NULL);
			if (s_pSstvView) {
				ok_feed = sstv_view_gui_capture_feed(s_pSstvView, s_guiCapWav);
			}
			UpdateWindow(hWnd);
			Sleep(150);
			_snwprintf(p1, MAX_PATH - 1, L"%s\\%s", s_guiCapDir,
				wmsstv_sh_is_force_ce5() ? L"gui_ce5.png" : L"gui_portrait.png");
			p1[MAX_PATH - 1] = L'\0';
			ok_p1 = wmsstv_capture_hwnd_to_png_w(hWnd, p1);
			if (!wmsstv_sh_is_force_ce5() && s_pSstvView) {
				_snwprintf(p2, MAX_PATH - 1, L"%s\\gui_landscape_480x272.png", s_guiCapDir);
				p2[MAX_PATH - 1] = L'\0';
				ok_p2 = sstv_view_capture_size_png_w(s_pSstvView, 480, 272, p2);
			}
			_snwprintf(plog, MAX_PATH - 1, L"%s\\%s", s_guiCapDir,
				wmsstv_sh_is_force_ce5() ? L"gui_ce5.log" : L"gui_gate.log");
			plog[MAX_PATH - 1] = L'\0';
			fp = _wfopen(plog, L"w");
			if (fp) {
				fprintf(fp, "=== WMSSTV GUI Capture Gate ===\n");
				fprintf(fp, "Lang=%s ForceCE5=%d AygShell=%d Feed=%d CaptureMain=%d CaptureLand480x272=%d\n",
					wmsstv_i18n_current_code(), wmsstv_sh_is_force_ce5(), wmsstv_sh_is_aygshell_available() ? 1 : 0, ok_feed, ok_p1, ok_p2);
				fprintf(fp, "%s\n", (ok_feed && ok_p1 && ok_p2) ? "GUI_GATE_PASS" : "GUI_GATE_FAIL");
				fclose(fp);
			}
			PostMessage(hWnd, WM_CLOSE, 0, 0);
			break;
		}
		if (wParam == 2) {
			ResetIdleCounter();
			SetTimer(hWnd, 2, 5000, 0);
		}
	}
	default:
		return DefWindowProc(hWnd, message, wParam, lParam);
  }
  return 0;
}

extern "C" BOOL main_pretranslate_message(MSG *msg)
{
	if (s_bSstvWorkspace && s_pSstvView != NULL) {
		if (sstv_view_pretranslate_msg(s_pSstvView, msg))
			return TRUE;
	}
/*
	static int nLagMsgCounter = 0;
	if (++ nLagMsgCounter == 10) {
		DWORD nTimeLag = GetTickCount() - msg->time;
		nLagMsgCounter = 0;
		if (nTimeLag > 10000) {
			waterfall_set_speed(&s_Waterfall, WATERFALL_SPEED_NORMAL);
			waterfall_set_magnification(&s_Waterfall, WATERFALL_MAG_0, TRUE);
			waterfall_update_menu(&s_Waterfall, s_hMenuWaterfall);
			OnCommand(s_hWndMain, ID_CHANNEL_CLOSE_OTHERS, 0);
			MessageBox(s_hWndMain, 
				_T("PocketDigi is overloaded.Waterfall speed and zoom were reset and secondary channels closed.\r\n")
				_T("Consider using lower waterfall speed and/or resolution and less secondary channels.\r\n"), 
				_T("PocketDigi: Attention"), MB_OK | MB_ICONEXCLAMATION);
			return TRUE;
		}
	}
*/
	if (msg->message == WM_KEYDOWN) {
		sndmodem_kill_autocq(&s_SndModem);
		if (msg->wParam == VK_ESCAPE) {
			OnCommand(s_hWndMain, ID_KILLTX, 0);
			return TRUE;
		} else if (! s_bIsSmartPhone && (msg->wParam >= VK_F1 && msg->wParam <= VK_F12)) {
			if (GetAsyncKeyState(VK_CONTROL) & 0x8000)
				OnCommand(s_hWndMain, ID_MACRO_EDIT1 + msg->wParam - VK_F1, 0);
			else
				OnCommand(s_hWndMain, ID_MACRO_EXECUTE1 + msg->wParam - VK_F1, 0);
		}
	}
#ifdef WIN32_PLATFORM_PSPC
	// Menu accelerators on Pocket PC
	else if (! s_bIsSmartPhone && msg->message == WM_SYSKEYDOWN && (msg->lParam & (1 << 29)) != 0) {
		RECT rectWnd;
		GetDesktopWindowRect(&rectWnd);
		++ rectWnd.bottom;
		if (msg->wParam == 't' || msg->wParam == 'T') {
			sliderpopup_close(&s_SliderPopup);
			TrackPopupMenu(s_hMenuTools, TPM_LEFTALIGN | TPM_BOTTOMALIGN, 0, rectWnd.bottom, 0, s_hWndMain, 0);
			return TRUE;
		}
		if (msg->wParam == 'c' || msg->wParam == 'C') {
			sliderpopup_close(&s_SliderPopup);
			TrackPopupMenu(s_hMenuChannels, TPM_LEFTALIGN | TPM_BOTTOMALIGN, 39, rectWnd.bottom, 0, s_hWndMain, 0);
			return TRUE;
		}
		if (msg->wParam == 'm' || msg->wParam == 'M') {
			sliderpopup_close(&s_SliderPopup);
			TrackPopupMenu(s_hMenuModem, TPM_LEFTALIGN | TPM_BOTTOMALIGN, 73, rectWnd.bottom, 0, s_hWndMain, 0);
			return TRUE;
		}
		if (msg->wParam == 'a' || msg->wParam == 'A') {
			sliderpopup_close(&s_SliderPopup);
			TrackPopupMenu(s_hMenuMacros, TPM_LEFTALIGN | TPM_BOTTOMALIGN, 120, rectWnd.bottom, 0, s_hWndMain, 0);
			return TRUE;
		}
	}
#endif /* WIN32_PLATFORM_PSPC */
	return FALSE;
}
