#include <windows.h>
#include <tchar.h>

#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <commctrl.h>

#ifdef WIN32_PLATFORM_PSPC
#include "platform/wm_shell_compat.h"
#endif /* WIN32_PLATFORM_PSPC */

#include "main.h"
#include "Version.h"
#include "devinfo.h"

#include "dlggen.h"
#include "resource.h"
#include "misc/winsupport.h"

extern HINSTANCE	g_hInst;
extern HWND			s_hWndMain;
extern BOOL			s_bIsSmartPhone;

#define ID_EDITBOX	100
#define ID_LABEL	101

static const TCHAR *s_aAboutLines[] = {
	0,
	_T("HF digital teletype for PocketPC"),
	_T("http://pocketdigi.sourceforge.net"),
	_T("Version ") VERSION,
	0,
	_T("Author: Vojtech Bubnik, OK1IAK"),
	_T("<bubnikv@seznam.cz>"),
	0,
	_T("Based on gMFSK"),
	_T("http://gmfsk.connect.fi/"),
	_T("Author: Tomi Manninen, OH2BNS"),
	_T("<oh2bns@sral.fi>"),
};

static const TCHAR *s_aCreditsLines[] = {
	0,
	_T("RSID based on Delphi code from and"),
	_T("CONTESTIA and RTTYM based on advices"),
	_T("by Patrick Lindecker F6CTE"),
};

static int CALLBACK PropSheetCallback(HWND hWnd, UINT uMsg, LPARAM lParam)
{
	switch (uMsg) 
	{
#ifndef _WIN32_WCE
	case PSCB_PRECREATE:
	{
		LPDLGTEMPLATE lpDT = (LPDLGTEMPLATE)lParam;
		RECT rect;
		GetDesktopWindowRect(&rect);
		// remove dialog border styles
		lpDT->style &= ~(DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_CENTER | DS_CENTERMOUSE);
		// add child window and clipping styles
		lpDT->style |= WS_OVERLAPPEDWINDOW  | DS_MODALFRAME | DS_ABSALIGN;
		lpDT->x = (short)(rect.right - lpDT->cx) / 2;
		lpDT->y = (short)(rect.bottom - lpDT->cy) / 2;
		return 0;
	}
#endif /* _WIN32_WCE */
	case PSCB_INITIALIZED:
	{
#ifndef WIN32_PLATFORM_PSPC
		dlggen_lpfnOldWndProc = (WNDPROC)SetWindowLong(hWnd, GWL_WNDPROC, (DWORD)dlggen_PropSheetWndProc);
#endif /* WIN32_PLATFORM_PSPC */
#ifndef _WIN32_WCE
		{
			HWND  hWndTab = PropSheet_GetTabControl(hWnd);
			HWND  hButton = GetDlgItem(hWnd, IDCANCEL);
			DWORD dwStyle = GetWindowLong(hWndTab, GWL_STYLE) |  TCS_BUTTONS | TCS_FLATBUTTONS;
			SetWindowLong(hWndTab, GWL_STYLE, dwStyle);
			TabCtrl_SetExtendedStyle(hWndTab, TCS_EX_FLATSEPARATORS);
			ShowWindow(hButton, SW_HIDE);
		}
#endif /* _WIN32_WCE */
#ifdef _WIN32_WCE
#ifndef WIN32_PLATFORM_PSPC
		{
			int  x, y;
			RECT rect;
			GetDesktopWindowRect(&rect);
			if (rect.bottom - rect.top < 240) {
				HDC	hDC	= GetDC(0);
				rect.left   = 0;
				rect.right  = GetDeviceCaps(hDC, HORZRES);
				rect.top    = 0;
				rect.bottom = GetDeviceCaps(hDC, VERTRES);
				ReleaseDC(0, hDC);
			}
			SetWindowPos(hWnd, HWND_TOPMOST,
				(rect.right - rect.left) / 2 - 160, (rect.bottom - rect.top) / 2 - 100, 
				320, 200, SWP_SHOWWINDOW);
		}
#endif /* WIN32_PLATFORM_PSPC */
#endif /* _WIN32_WCE */
//		PropSheet_CancelToClose(hWnd);
		break;
	}
#ifdef WIN32_PLATFORM_PSPC
case PSCB_GETVERSION:
		return COMCTL32_VERSION;
#endif /* WIN32_PLATFORM_PSPC */
	}

	return 0;
}

static INT_PTR CALLBACK AboutDlgProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	int i;

	switch (uMsg) {
	case WM_INITDIALOG:
	{
		HFONT hFont = (HFONT)SendMessage(hwnd, WM_GETFONT, 0, 0);
		HWND  hControl;
		for (i = 0; i < sizeof(s_aAboutLines) / sizeof(TCHAR*); ++ i)
			if (s_aAboutLines[i] != 0) {
				hControl = CreateWindowEx(0, _T("Static"), s_aAboutLines[i], WS_CHILD | WS_VISIBLE | SS_CENTER,
					5, 5 + i * 9, 150, 10,
					hwnd, (HMENU)(ID_LABEL + i), g_hInst, NULL);
				SendMessage(hControl, WM_SETFONT, (WPARAM)hFont, MAKELPARAM(TRUE, 0));
			}
		break;
	}
	case WM_SIZE:
	{
		RECT rectWnd;
		int iLine = 5;
		HDWP *dwp = BeginDeferWindowPos(sizeof(s_aAboutLines) / sizeof(TCHAR*));
		if (dwp == 0)
			return 0;
		GetClientRect(hwnd, &rectWnd);
		for (i = 0; i < sizeof(s_aAboutLines) / sizeof(TCHAR*); ++ i)
			if (s_aAboutLines[i] == 0)
				iLine += 6;
			else
				dwp = DeferWindowPos(dwp, GetDlgItem(hwnd, ID_LABEL + i), 0, 
					0, iLine, rectWnd.right, 15, DLGGEN_MOVEWNDFLAGS), iLine += 15;
		EndDeferWindowPos(dwp);
		break;
	}
#ifdef WIN32_PLATFORM_PSPC
	case WM_COMMAND:
		if (LOWORD(wParam) == ID_NEXT_PAGE) {
			PropSheet_SetCurSel(GetParent(hwnd), 0, 1);
			return TRUE;
		}
		break;
#endif /* WIN32_PLATFORM_PSPC */
	case WM_NOTIFY:
		if (((LPNMHDR)lParam)->code == PSN_SETACTIVE) {
#ifdef WIN32_PLATFORM_PSPC
			SHMENUBARINFO	mbi;
			memset(&mbi, 0, sizeof(SHMENUBARINFO));
			mbi.cbSize		= sizeof(SHMENUBARINFO);
			mbi.hwndParent	= GetParent(hwnd);
			mbi.hInstRes    = g_hInst;
			if (s_bIsSmartPhone)
				mbi.nToolBarId = IDR_MB_SPHONE_OKNEXT;
			else
				mbi.dwFlags	= SHCMBF_EMPTYBAR;
			wmsstv_sh_create_menubar(&mbi);
#else /* WIN32_PLATFORM_PSPC */
			dlggen_PropSheetRefreshLayout(hwnd);
#endif /* WIN32_PLATFORM_PSPC */
		}
		break;
#ifndef _WIN32_WCE
	case WM_CTLCOLORDLG:
        return (BOOL)GetStockObject(WHITE_BRUSH);
	case WM_CTLCOLORSTATIC: 
        return (BOOL)GetStockObject(WHITE_BRUSH);
#endif /* _WIN32_WCE */
    } 
    return FALSE;
}

static INT_PTR CALLBACK CreditsDlgProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	int i;

	switch (uMsg) {
	case WM_INITDIALOG:
	{
		HFONT hFont = (HFONT)SendMessage(hwnd, WM_GETFONT, 0, 0);
		HWND  hControl;
		for (i = 0; i < sizeof(s_aCreditsLines) / sizeof(TCHAR*); ++ i)
			if (s_aAboutLines[i] != 0) {
				hControl = CreateWindowEx(0, _T("Static"), s_aCreditsLines[i], WS_CHILD | WS_VISIBLE | SS_CENTER,
					5, 5 + i * 9, 150, 10,
					hwnd, (HMENU)(ID_LABEL + i), g_hInst, NULL);
				SendMessage(hControl, WM_SETFONT, (WPARAM)hFont, MAKELPARAM(TRUE, 0));
			}
		break;
	}
	case WM_SIZE:
	{
		RECT rectWnd;
		int iLine = 5;
		HDWP *dwp = BeginDeferWindowPos(sizeof(s_aCreditsLines) / sizeof(TCHAR*));
		if (dwp == 0)
			return 0;
		GetClientRect(hwnd, &rectWnd);
		for (i = 0; i < sizeof(s_aCreditsLines) / sizeof(TCHAR*); ++ i)
			if (s_aCreditsLines[i] == 0)
				iLine += 6;
			else
				dwp = DeferWindowPos(dwp, GetDlgItem(hwnd, ID_LABEL + i), 0, 
					0, iLine, rectWnd.right, 15, DLGGEN_MOVEWNDFLAGS), iLine += 15;
		EndDeferWindowPos(dwp);
		break;
	}
#ifdef WIN32_PLATFORM_PSPC
	case WM_COMMAND:
		if (LOWORD(wParam) == ID_NEXT_PAGE) {
			PropSheet_SetCurSel(GetParent(hwnd), 0, 2);
			return TRUE;
		}
		break;
#endif /* WIN32_PLATFORM_PSPC */
	case WM_NOTIFY:
		if (((LPNMHDR)lParam)->code == PSN_SETACTIVE) {
#ifdef WIN32_PLATFORM_PSPC
			SHMENUBARINFO	mbi;
			memset(&mbi, 0, sizeof(SHMENUBARINFO));
			mbi.cbSize		= sizeof(SHMENUBARINFO);
			mbi.hwndParent	= GetParent(hwnd);
			mbi.hInstRes    = g_hInst;
			if (s_bIsSmartPhone)
				mbi.nToolBarId = IDR_MB_SPHONE_OKNEXT;
			else
				mbi.dwFlags	= SHCMBF_EMPTYBAR;
			wmsstv_sh_create_menubar(&mbi);
#else /* WIN32_PLATFORM_PSPC */
			dlggen_PropSheetRefreshLayout(hwnd);
#endif /* WIN32_PLATFORM_PSPC */
		}
		break;
#ifndef _WIN32_WCE
	case WM_CTLCOLORDLG:
        return (BOOL)GetStockObject(WHITE_BRUSH);
	case WM_CTLCOLORSTATIC: 
        return (BOOL)GetStockObject(NULL_BRUSH);
#endif /* _WIN32_WCE */
    }
    return FALSE;
}

static INT_PTR CALLBACK DevInfoDlgProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg) {
	case WM_INITDIALOG:
	{
		HFONT hFont = (HFONT)SendMessage(hwnd, WM_GETFONT, 0, 0);
		HWND  hBox = CreateWindowEx(0, _T("EDIT"), _T(""),
			WS_BORDER | WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_AUTOVSCROLL | ES_MULTILINE | ES_READONLY,
			5, 5, 150, 10,
			hwnd, (HMENU)ID_EDITBOX, g_hInst, NULL);
		SendMessage(hBox, WM_SETFONT, (WPARAM)hFont, MAKELPARAM(TRUE, 0));
		ExpandSysInfo(hBox);
		ExpandDeviceCaps(hBox);
		ExpandSoundInfo(hBox);
		break;
	}
	case WM_SIZE:
	{
		RECT rectWnd;
		GetClientRect(hwnd, &rectWnd);
		MoveWindow(GetDlgItem(hwnd, ID_EDITBOX), 
#ifdef WIN32_PLATFORM_PSPC
			-1, -1, rectWnd.right + 2, rectWnd.bottom + 2,
#else  /* WIN32_PLATFORM_PSPC */
			0, 0, rectWnd.right, rectWnd.bottom,
#endif /* WIN32_PLATFORM_PSPC */
			TRUE);
		return 0;
	}
#ifdef WIN32_PLATFORM_PSPC
	case WM_COMMAND:
		if (LOWORD(wParam) == ID_EXPORTTOFILE) {
			HWND	hEditBox = GetDlgItem(hwnd, ID_EDITBOX);
			TCHAR	szPath[MAX_PATH];
			if (devinfo_write_to_file(hEditBox, szPath)) {
				TCHAR buf[MAX_PATH + 100] = _T("Log was saved to a file\r\n");
				_tcscat(buf, szPath);
				MessageBox(hwnd, buf, _T("PocketDigi"), MB_ICONINFORMATION | MB_OK);
			} else
				MessageBox(hwnd, _T("Cannot create log file."), _T("PocketDigi"), MB_ICONERROR | MB_OK);
			return TRUE;
		} else if (LOWORD(wParam) == ID_NEXT_PAGE) {
			PropSheet_SetCurSel(GetParent(hwnd), 0, 0);
			return TRUE;
		}
		break;
#endif /* WIN32_PLATFORM_PSPC */
	case WM_CTLCOLOREDIT:
	case WM_CTLCOLORSTATIC:
        return (BOOL)GetStockObject(WHITE_BRUSH);
	case WM_NOTIFY:
		if (((LPNMHDR)lParam)->code == PSN_SETACTIVE) {
#ifdef WIN32_PLATFORM_PSPC
			SHMENUBARINFO mbi;
			memset(&mbi, 0, sizeof(SHMENUBARINFO));
			mbi.cbSize		= sizeof(SHMENUBARINFO);
			mbi.hwndParent	= GetParent(hwnd);
			mbi.hInstRes    = g_hInst;
			if (s_bIsSmartPhone)
				mbi.nToolBarId = IDR_MB_SPHONE_OKMENU;
			else
				mbi.nToolBarId = IDR_MB_PPC_DEVINFO;
			wmsstv_sh_create_menubar(&mbi);
			if (s_bIsSmartPhone) {
				TBBUTTONINFO tbbi;
				HMENU hMenu;
				memset(&tbbi, 0, sizeof(tbbi));
				tbbi.cbSize = sizeof(tbbi); 
				tbbi.dwMask = TBIF_LPARAM;
				SendMessage(mbi.hwndMB, TB_GETBUTTONINFO, ID_MENU, (LPARAM)&tbbi); 
				hMenu = (HMENU)tbbi.lParam;
				DeleteMenu(hMenu, 0, MF_BYPOSITION);
				AppendMenu(hMenu, MF_ENABLED | MF_STRING, ID_NEXT_PAGE, _T("Next Page"));
				AppendMenu(hMenu, MF_ENABLED | MF_STRING, ID_EXPORTTOFILE, _T("Export to File"));
			}
#else /* WIN32_PLATFORM_PSPC */
			dlggen_PropSheetRefreshLayout(hwnd);
#endif /* WIN32_PLATFORM_PSPC */
			SendMessage(GetDlgItem(hwnd, ID_EDITBOX), EM_SETSEL, 0, -1);
			SetFocus(GetDlgItem(hwnd, ID_EDITBOX));
		}
		break;
    }
    return FALSE;
}

void about_show()
{
    PROPSHEETPAGE	psp[3];
    PROPSHEETHEADER psh;

	memset(psp, 0, sizeof(psp));

    psp[0].dwSize		= sizeof(PROPSHEETPAGE);
    psp[0].dwFlags		= PSP_DEFAULT | PSP_USETITLE;
    psp[0].hInstance	= g_hInst;
	psp[0].pszTemplate	= MAKEINTRESOURCE(IDD_DIALOG_GENERIC);
	psp[0].pszTitle		= _T("About");
    psp[0].pfnDlgProc	= AboutDlgProc;

    psp[1].dwSize		= sizeof(PROPSHEETPAGE);
    psp[1].dwFlags		= PSP_DEFAULT | PSP_USETITLE;
    psp[1].hInstance	= g_hInst;
	psp[1].pszTemplate	= MAKEINTRESOURCE(IDD_DIALOG_GENERIC);
	psp[1].pszTitle		= _T("Credits");
    psp[1].pfnDlgProc	= CreditsDlgProc;

    psp[2].dwSize		= sizeof(PROPSHEETPAGE);
    psp[2].dwFlags		= PSP_DEFAULT | PSP_USETITLE;
    psp[2].hInstance	= g_hInst;
	psp[2].pszTemplate	= MAKEINTRESOURCE(IDD_DIALOG_GENERIC);
	psp[2].pszTitle		= _T("Device Info");
    psp[2].pfnDlgProc	= DevInfoDlgProc;

	memset(&psh, 0, sizeof(psh));
    psh.dwSize			= sizeof(PROPSHEETHEADER);
    psh.dwFlags			= PSH_PROPSHEETPAGE | PSH_USECALLBACK | PSH_NOAPPLYNOW
#ifdef WIN32_PLATFORM_PSPC
		| PSH_MAXIMIZE
#else /* WIN32_PLATFORM_PSPC */
#ifndef _WIN32_WCE
		| PSH_NOCONTEXTHELP
#endif /* _WIN32_WCE */
#endif /* WIN32_PLATFORM_PSPC */
		;
    psh.hwndParent		= s_hWndMain;
    psh.hInstance		= g_hInst;
    psh.pszIcon			= NULL;
    psh.pszCaption		= (LPCTSTR)_T("PocketDigi - About");
    psh.nPages			= sizeof(psp) / sizeof(PROPSHEETPAGE);
    psh.ppsp			= (LPCPROPSHEETPAGE) &psp;
	psh.pfnCallback		= PropSheetCallback;

    PropertySheet(&psh);
	ResetIdleCounter();
}
