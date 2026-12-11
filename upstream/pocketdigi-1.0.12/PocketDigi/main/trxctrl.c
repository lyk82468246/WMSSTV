#include <stdlib.h>
#include <stdio.h>
#include "main.h"
#include "trxctrl.h"
#include "sndmodem.h"
#include "dlggen.h"
#include "../misc/mixer.h"
#include "../misc/winsupport.h"
#include "../resource.h"

TrxCtrl	g_TrxCtrl;

BOOL trxctrl_init(TrxCtrl *pCtrl)
{
	memset(pCtrl, 0, sizeof(TrxCtrl));
	trxctrl_load(pCtrl);
	return TRUE;
}

void trxctrl_destroy(TrxCtrl *pCtrl)
{
	CloseHandle(pCtrl->hCOM);
	memset(pCtrl, 0, sizeof(TrxCtrl));
}

void trxctrl_copy(TrxCtrl *pDst, const TrxCtrl *pSrc)
{
	pDst->nType				= pSrc->nType;
	pDst->nCOM				= pSrc->nCOM;
	pDst->nMaskDtrRts		= pSrc->nMaskDtrRts;
	pDst->nTxDelay			= pSrc->nTxDelay;
	pDst->nTxTail			= pSrc->nTxTail;
	pDst->nAts3Preamble		= pSrc->nAts3Preamble;
	pDst->nAts3Postamble	= pSrc->nAts3Preamble;
	pDst->nAts3FreqOffset	= pSrc->nAts3FreqOffset;
	pDst->nAts3Psk31Delay	= pSrc->nAts3Psk31Delay;
	pDst->nAts3Psk63Delay	= pSrc->nAts3Psk31Delay;
	pDst->hCOM				= 0;
	pDst->nAts3Bits			= 0;
}

void trxctrl_load(TrxCtrl *pCtrl)
{
	HKEY  hKey   = 0;
	DWORD dwType = REG_DWORD;
	DWORD dwSize = 4;

	trxctrl_load_defaults(pCtrl);

	if (RegOpenKeyEx(HKEY_CURRENT_USER, _T("Software\\OK1IAK\\PocketDigi\\TrxCtrl"), 0,
		KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE | KEY_READ, &hKey) != ERROR_SUCCESS)
		return;

	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKey, _T("Type"),		     0, &dwType, (LPBYTE)&pCtrl->nType,				&dwSize);
	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKey, _T("COM"),			 0, &dwType, (LPBYTE)&pCtrl->nCOM,				&dwSize);
	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKey, _T("TxDelay"),		 0, &dwType, (LPBYTE)&pCtrl->nTxDelay,			&dwSize);
	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKey, _T("TxTail"),			 0, &dwType, (LPBYTE)&pCtrl->nTxTail,			&dwSize);
	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKey, _T("Ats3FreqOffset"),  0, &dwType, (LPBYTE)&pCtrl->nAts3FreqOffset,	&dwSize);
	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKey, _T("Ats3Preamble"),    0, &dwType, (LPBYTE)&pCtrl->nAts3Preamble,		&dwSize);
	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKey, _T("Ats3Postamble"),   0, &dwType, (LPBYTE)&pCtrl->nAts3Postamble,	&dwSize);
	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKey, _T("Ats3Psk31Delay"),   0, &dwType, (LPBYTE)&pCtrl->nAts3Psk31Delay,	&dwSize);
	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKey, _T("Ats3Psk63Delay"),   0, &dwType, (LPBYTE)&pCtrl->nAts3Psk63Delay,	&dwSize);

	RegCloseKey(hKey);

	if (pCtrl->nType > TRXCTRL_ATS3_MANCHESTER)
		pCtrl->nType = TRXCTRL_NONE;
	if (pCtrl->nCOM < 1 || pCtrl->nCOM > 9)
		pCtrl->nCOM = 1;
}

void trxctrl_load_defaults(TrxCtrl *pCtrl)
{
	pCtrl->nType = TRXCTRL_NONE;
	pCtrl->nCOM = 1;
	pCtrl->nTxDelay		   = 0;
	pCtrl->nTxTail		   = 0;
	pCtrl->nAts3Preamble   = 50;
	pCtrl->nAts3Postamble  = 50;
	pCtrl->nAts3FreqOffset =  /* CW BFO */ /* 573 */ 600 << FREQ_FRAC_BITS;
	pCtrl->nAts3Psk31Delay = 0;
	pCtrl->nAts3Psk63Delay = 0;
}

void trxctrl_store(TrxCtrl *pCtrl)
{
	HKEY  hKey = 0;
	DWORD dwDisposition = 0;

	if (RegCreateKeyEx(HKEY_CURRENT_USER, _T("Software\\OK1IAK\\PocketDigi\\TrxCtrl"), 0, 0,
		REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, 0, &hKey, &dwDisposition) != ERROR_SUCCESS)
		return;

	RegSetValueEx(hKey, _T("Type"),	0, REG_DWORD, (LPBYTE)&pCtrl->nType, 4);
	RegSetValueEx(hKey, _T("COM"),  0, REG_DWORD, (LPBYTE)&pCtrl->nCOM,  4);
	RegSetValueEx(hKey, _T("TxDelay"),        0, REG_DWORD, (LPBYTE)&pCtrl->nTxDelay,        4);
	RegSetValueEx(hKey, _T("TxTail"),         0, REG_DWORD, (LPBYTE)&pCtrl->nTxTail,         4);
	RegSetValueEx(hKey, _T("Ats3FreqOffset"), 0, REG_DWORD, (LPBYTE)&pCtrl->nAts3FreqOffset, 4);
	RegSetValueEx(hKey, _T("Ats3Preamble"),	  0, REG_DWORD, (LPBYTE)&pCtrl->nAts3Preamble,   4);
	RegSetValueEx(hKey, _T("Ats3Postamble"),  0, REG_DWORD, (LPBYTE)&pCtrl->nAts3Postamble,  4);
	RegSetValueEx(hKey, _T("Ats3Psk31Delay"), 0, REG_DWORD, (LPBYTE)&pCtrl->nAts3Psk31Delay, 4);
	RegSetValueEx(hKey, _T("Ats3Psk63Delay"), 0, REG_DWORD, (LPBYTE)&pCtrl->nAts3Psk63Delay, 4);

	RegCloseKey(hKey);
}

#define ID_TRXCTRL_NONE	101
#define ID_COMBO_COM	200
#define ID_ATS_TONE_LABEL		201
#define ID_ATS_TONE_EDIT		202
#define ID_ATS_TONE_SPIN		202
#define ID_ATS_TEST				203

#define ID_LABEL				300
#define ID_TXDELAY				401
#define ID_TXTAIL				402
#define ID_ATS3PREAMBLE			403
#define ID_ATS3POSTAMBLE		404
#define ID_ATS3PSK31DELAY		405
#define ID_ATS3PSK63DELAY		406

extern SndModem	s_SndModem;

static BOOL ValidatePage1(HWND hwnd)
{
	HWND   hCombo = GetDlgItem(hwnd, ID_COMBO_COM);
	HWND   hEdit  = GetDlgItem(hwnd, ID_ATS_TONE_EDIT);
	TCHAR  buf[80];
	TCHAR  *err = 0;
	double dOffset = 0;
	int    i;
	for (i = TRXCTRL_NONE; i <= TRXCTRL_ATS3_MANCHESTER; ++ i)
		if (SendMessage(GetDlgItem(hwnd, ID_TRXCTRL_NONE + i), BM_GETCHECK, 0, 0))
			g_TrxCtrl.nType = i;
	i = SendMessage(hCombo, CB_GETCURSEL, 0, 0);
	SendMessage(hCombo, CB_GETLBTEXT, i, (LPARAM)buf);
	g_TrxCtrl.nCOM = buf[3] - '1' + 1;
	GetWindowText(hEdit, buf, 80);
	RemoveWhiteSpacesLeftRight(buf);
	dOffset = _tcstod(buf, &err);
	if (err == 0 || *err != 0 || dOffset < 200.0 || dOffset > 2000.0) {
		MessageBox(hwnd, _T("Invalid ATS3 offset.\r\nTone about 600Hz is expected."), 
			_T("PocketDigi error"), MB_ICONERROR | MB_OK);
		return FALSE;
	}
	g_TrxCtrl.nAts3FreqOffset = (int)(dOffset * 16 + 0.5);
	return TRUE;
}

static BOOL ValidatePage2(HWND hwnd)
{
	TCHAR  buf[50];
	float  fDelay;
	TCHAR *endptr;
	GetWindowText(GetDlgItem(hwnd, ID_TXDELAY),       buf, 50);
	g_TrxCtrl.nTxDelay		= _ttoi(buf);
	if (g_TrxCtrl.nTxDelay > 500) {
		MessageBox(hwnd, _T("Invalid TX delay.\r\nMaximum 500 msec allowed."), 
			_T("PocketDigi error"), MB_ICONERROR | MB_OK);
		return FALSE;
	}
	GetWindowText(GetDlgItem(hwnd, ID_TXTAIL),        buf, 50);
	g_TrxCtrl.nTxTail		= _ttoi(buf);
	if (g_TrxCtrl.nTxTail > 500) {
		MessageBox(hwnd, _T("Invalid TX tail.\r\nMaximum 500 msec allowed."), 
			_T("PocketDigi error"), MB_ICONERROR | MB_OK);
		return FALSE;
	}
	GetWindowText(GetDlgItem(hwnd, ID_ATS3PREAMBLE),  buf, 50);
	g_TrxCtrl.nAts3Preamble = _ttoi(buf);
	if (g_TrxCtrl.nAts3Preamble > 500) {
		MessageBox(hwnd, _T("Invalid ATS3 preamble.\r\nMaximum 500 msec allowed."), 
			_T("PocketDigi error"), MB_ICONERROR | MB_OK);
		return FALSE;
	}
	GetWindowText(GetDlgItem(hwnd, ID_ATS3POSTAMBLE), buf, 50);
	g_TrxCtrl.nAts3Postamble = _ttoi(buf);
	if (g_TrxCtrl.nAts3Postamble > 500) {
		MessageBox(hwnd, _T("Invalid ATS3 postamble.\r\nMaximum 500 msec allowed."), 
			_T("PocketDigi error"), MB_ICONERROR | MB_OK);
		return FALSE;
	}
	GetWindowText(GetDlgItem(hwnd, ID_ATS3PSK31DELAY), buf, 50);
	fDelay = (float)_tcstod(buf, &endptr);
	if (endptr == 0 || *endptr != 0 || fDelay < 0.0f || fDelay > 13.0f) {
		MessageBox(hwnd, _T("Invalid ATS3 psk31 delay.\r\nMaximum 13 msec allowed."), 
			_T("PocketDigi error"), MB_ICONERROR | MB_OK);
		return FALSE;
	}
	g_TrxCtrl.nAts3Psk31Delay = (int)(fDelay * 8.0f + 0.5f);
	GetWindowText(GetDlgItem(hwnd, ID_ATS3PSK63DELAY), buf, 50);
	fDelay = (float)_tcstod(buf, &endptr);
	if (endptr == 0 || *endptr != 0 || fDelay < 0.0f || fDelay > 5) {
		MessageBox(hwnd, _T("Invalid ATS3 psk63 delay.\r\nMaximum 5 msec allowed."), 
			_T("PocketDigi error"), MB_ICONERROR | MB_OK);
		return FALSE;
	}
	g_TrxCtrl.nAts3Psk63Delay = (int)(fDelay * 8.0f + 0.5f);
	return TRUE;
}

#ifdef WIN32_PLATFORM_PSPC
static void UpdateMenuBar(HWND hwnd)
{
	SHMENUBARINFO	mbi;
	BOOL			bATS3 = TRUE; // g_TrxCtrl.nType == TRXCTRL_ATS3_BELL202 || g_TrxCtrl.nType == TRXCTRL_ATS3_MANCHESTER;
	memset(&mbi, 0, sizeof(SHMENUBARINFO));
	mbi.cbSize		= sizeof(SHMENUBARINFO);
	mbi.hwndParent	= GetParent(hwnd);
	mbi.hInstRes    = g_hInst;
	if (s_bIsSmartPhone)
		mbi.nToolBarId = bATS3 ? IDR_MB_SPHONE_OKMENU : IDR_MB_SPHONE_OKNEXT;
	else
		mbi.dwFlags	= SHCMBF_EMPTYBAR;
	SHCreateMenuBar(&mbi);
	if (s_bIsSmartPhone && bATS3) {
		TBBUTTONINFO tbbi;
		HMENU hMenu;
		memset(&tbbi, 0, sizeof(tbbi));
		tbbi.cbSize = sizeof(tbbi); 
		tbbi.dwMask = TBIF_LPARAM;
		SendMessage(mbi.hwndMB, TB_GETBUTTONINFO, ID_MENU, (LPARAM)&tbbi); 
		hMenu = (HMENU)tbbi.lParam;
		DeleteMenu(hMenu, 0, MF_BYPOSITION);
		AppendMenu(hMenu, MF_ENABLED | MF_STRING, ID_NEXT_PAGE, _T("Next Page"));
		AppendMenu(hMenu, MF_ENABLED | MF_STRING, ID_ATS_TEST, _T("Test ATS3"));
	}
}
#endif /* WIN32_PLATFORM_PSPC */

INT_PTR CALLBACK trxctrl_dlgproc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	int res;
	
	if (uMsg == WM_INITDIALOG) {
		HWND   hWndRadio = GetDlgItem(hwnd, ID_TRXCTRL_NONE + g_TrxCtrl.nType);
		HWND   hWndCombo = GetDlgItem(hwnd, ID_COMBO_COM);
		HWND   hWndTone	 = GetDlgItem(hwnd, ID_ATS_TONE_EDIT);
		TCHAR  buf[128];
		int    i;
		int    nItems = 0;
		int    iFound = 0;
		HANDLE hCOM;
		BOOL   bATS3 = 
			SendMessage(GetDlgItem(hwnd, ID_TRXCTRL_NONE + TRXCTRL_ATS3_BELL202),	 BM_GETCHECK, 0, 0) ||
			SendMessage(GetDlgItem(hwnd, ID_TRXCTRL_NONE + TRXCTRL_ATS3_MANCHESTER), BM_GETCHECK, 0, 0);
		SendMessage(hWndRadio, BM_SETCHECK, BST_CHECKED, 0);
		EnableWindow(hWndCombo, SendMessage(GetDlgItem(hwnd, ID_TRXCTRL_NONE + TRXCTRL_COM), BM_GETCHECK, 0, 0));
		EnableWindow(GetDlgItem(hwnd, ID_ATS_TONE_EDIT), bATS3);
		EnableWindow(GetDlgItem(hwnd, ID_ATS_TEST), bATS3);
		for (i = 1; i < 10; ++ i) {
			_stprintf(buf, _T("COM%d:"), i);
			hCOM = CreateFile(buf, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, 0);
			if (hCOM != INVALID_HANDLE_VALUE) {
				CloseHandle(hCOM);
				if (g_TrxCtrl.nCOM == i)
					iFound = nItems;
				++ nItems;
				SendMessage(hWndCombo, CB_ADDSTRING, 0, (LPARAM)buf);
			}
		}
		SendMessage(hWndCombo, CB_SETCURSEL, iFound, 0);
		{
			TCHAR buf[80];
			TCHAR *ptr = buf;
			_stprintf(buf, _T("%8.2f"), (double)g_TrxCtrl.nAts3FreqOffset / (double)FREQ_FRAC_VALUE);
			while (*ptr == ' ')
				++ ptr;
			SetWindowText(hWndTone, ptr);
		}
	} else if (uMsg == WM_SIZE) {
		RECT rectDlg, rectButton;
		HWND hButton = GetDlgItem(hwnd, ID_ATS_TEST);
		GetClientRect(hwnd, &rectDlg);
		GetWindowRect(hButton, &rectButton);
		ScreenToClient(hwnd, (LPPOINT)(&rectButton.left));
		ScreenToClient(hwnd, (LPPOINT)(&rectButton.right));
		SetWindowPos(hButton, 0, 
			rectDlg.right - (rectButton.right - rectButton.left), rectButton.top, 
			rectButton.right - rectButton.left, rectButton.bottom - rectButton.top,
			DLGGEN_MOVEWNDFLAGS);
	} else if (uMsg == WM_COMMAND) {
		if (LOWORD(wParam) == ID_ATS_TEST) {
			if (ValidatePage1(hwnd)) {
				UCHAR pdgi[] = { 0x16, 0x0c, 0x0e, 0x04 }; // pdgi
				trxctrl_ats3_command(&g_TrxCtrl, &s_SndModem, 1 /* morse echo */, pdgi, 4);
			}
			return TRUE;
		} else if (LOWORD(wParam) >= ID_TRXCTRL_NONE && LOWORD(wParam) <= ID_TRXCTRL_NONE + TRXCTRL_ATS3_MANCHESTER) {
			BOOL bATS3 = 
				SendMessage(GetDlgItem(hwnd, ID_TRXCTRL_NONE + TRXCTRL_ATS3_BELL202),	 BM_GETCHECK, 0, 0) ||
				SendMessage(GetDlgItem(hwnd, ID_TRXCTRL_NONE + TRXCTRL_ATS3_MANCHESTER), BM_GETCHECK, 0, 0);
			EnableWindow(GetDlgItem(hwnd, ID_COMBO_COM), SendMessage(GetDlgItem(hwnd, ID_TRXCTRL_NONE + TRXCTRL_COM), BM_GETCHECK, 0, 0));
			EnableWindow(GetDlgItem(hwnd, ID_ATS_TONE_EDIT), bATS3);
#ifdef WIN32_PLATFORM_PSPC
			if (s_bIsSmartPhone)
				UpdateMenuBar(hwnd);
			else
#endif /* WIN32_PLATFORM_PSPC */
			EnableWindow(GetDlgItem(hwnd, ID_ATS_TEST), bATS3);
		}
#ifdef WIN32_PLATFORM_PSPC
		else if (LOWORD(wParam) == ID_NEXT_PAGE) {
			//FIXME next page
			PropSheet_SetCurSel(GetParent(hwnd), 0, 1);
			return TRUE;
		}
#endif /* WIN32_PLATFORM_PSPC */
	} else if (uMsg == WM_NOTIFY) {
		switch (((LPNMHDR)lParam)->code) {
		case PSN_APPLY:
			SetWindowLong(hwnd, DWL_MSGRESULT, ValidatePage1(hwnd) ? PSNRET_NOERROR : PSNRET_INVALID_NOCHANGEPAGE);
			return TRUE;
		case PSN_KILLACTIVE:
			SetWindowLong(hwnd, DWL_MSGRESULT, ! ValidatePage1(hwnd));
			return TRUE;
		case PSN_SETACTIVE:
#ifdef WIN32_PLATFORM_PSPC
			UpdateMenuBar(hwnd);
#else /* WIN32_PLATFORM_PSPC */
			dlggen_PropSheetRefreshLayout(hwnd);
#endif /* WIN32_PLATFORM_PSPC */
			return TRUE;
		case PSN_QUERYCANCEL:
		{
			DlgTemplate *tmpl = (DlgTemplate*)GetWindowLong(hwnd, GWL_USERDATA);
			_ASSERT(tmpl != 0);
			trxctrl_copy(&g_TrxCtrl, (TrxCtrl*)tmpl->pData);
			return FALSE; // allow cancel
		}
		}
	}

	res = dlggen_sheetproc(hwnd, uMsg, wParam, lParam);
	if (res >= 0)
		return res;

    return FALSE;
}

INT_PTR CALLBACK TimingDlgProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	int res;
	
	switch (uMsg)
	{
	case WM_INITDIALOG:
	{
		TCHAR buf[80];
		SendMessage(GetDlgItem(hwnd, ID_TXDELAY),       EM_LIMITTEXT, 3, 0);
		SendMessage(GetDlgItem(hwnd, ID_TXTAIL),        EM_LIMITTEXT, 3, 0);
		SendMessage(GetDlgItem(hwnd, ID_ATS3PREAMBLE),  EM_LIMITTEXT, 3, 0);
		SendMessage(GetDlgItem(hwnd, ID_ATS3POSTAMBLE), EM_LIMITTEXT, 3, 0);
		_stprintf(buf, _T("%d"), g_TrxCtrl.nTxDelay);
		SetWindowText(GetDlgItem(hwnd, ID_TXDELAY), buf);
		_stprintf(buf, _T("%d"), g_TrxCtrl.nTxTail);
		SetWindowText(GetDlgItem(hwnd, ID_TXTAIL), buf);
		_stprintf(buf, _T("%d"), g_TrxCtrl.nAts3Preamble);
		SetWindowText(GetDlgItem(hwnd, ID_ATS3PREAMBLE), buf);
		_stprintf(buf, _T("%d"), g_TrxCtrl.nAts3Postamble);
		SetWindowText(GetDlgItem(hwnd, ID_ATS3POSTAMBLE), buf);
		_stprintf(buf, _T("%5.2f"), (float)g_TrxCtrl.nAts3Psk31Delay * 0.125f);
		SetWindowText(GetDlgItem(hwnd, ID_ATS3PSK31DELAY), buf);
		_stprintf(buf, _T("%5.2f"), (float)g_TrxCtrl.nAts3Psk63Delay * 0.125f);
		SetWindowText(GetDlgItem(hwnd, ID_ATS3PSK63DELAY), buf);
		break;
	}
	case WM_NOTIFY:
    	switch (((NMHDR FAR *) lParam)->code) 
    	{
		case PSN_SETACTIVE:
		{
			BOOL bATS3Enabled = g_TrxCtrl.nType == TRXCTRL_ATS3_BELL202 || g_TrxCtrl.nType == TRXCTRL_ATS3_MANCHESTER;
			EnableWindow(GetDlgItem(hwnd, ID_ATS3PREAMBLE),   bATS3Enabled);
			EnableWindow(GetDlgItem(hwnd, ID_ATS3POSTAMBLE),  bATS3Enabled);
			EnableWindow(GetDlgItem(hwnd, ID_ATS3PSK31DELAY), bATS3Enabled);
			EnableWindow(GetDlgItem(hwnd, ID_ATS3PSK63DELAY), bATS3Enabled);
			EnableWindow(GetDlgItem(hwnd, ID_ATS_TEST), bATS3Enabled);
#ifdef WIN32_PLATFORM_PSPC
			UpdateMenuBar(hwnd);
#else /* WIN32_PLATFORM_PSPC */
			dlggen_PropSheetRefreshLayout(hwnd);
#endif /* WIN32_PLATFORM_PSPC */
			return TRUE;
			break;
		}
		case PSN_APPLY:
			SetWindowLong(hwnd, DWL_MSGRESULT, ValidatePage2(hwnd) ? PSNRET_NOERROR : PSNRET_INVALID_NOCHANGEPAGE);
			return TRUE;
		case PSN_KILLACTIVE:
			SetWindowLong(hwnd, DWL_MSGRESULT, ! ValidatePage2(hwnd));
			return TRUE;
		case PSN_QUERYCANCEL:
		{
			DlgTemplate *tmpl = (DlgTemplate*)GetWindowLong(hwnd, GWL_USERDATA);
			_ASSERT(tmpl != 0);
			trxctrl_copy(&g_TrxCtrl, (TrxCtrl*)tmpl->pData);
			return FALSE; // allow cancel
		}
		}
		break;
	case WM_SIZE:
	{
		RECT rectDlg, rectButton;
		HWND hButton = GetDlgItem(hwnd, ID_ATS_TEST);
		GetClientRect(hwnd, &rectDlg);
		GetWindowRect(hButton, &rectButton);
		ScreenToClient(hwnd, (LPPOINT)(&rectButton.left));
		ScreenToClient(hwnd, (LPPOINT)(&rectButton.right));
		SetWindowPos(hButton, 0,
			rectDlg.right - (rectButton.right - rectButton.left), rectButton.top,
			rectButton.right - rectButton.left, rectButton.bottom - rectButton.top,
			DLGGEN_MOVEWNDFLAGS);
		break;
	}
	case WM_COMMAND:
	{
		if (LOWORD(wParam) == ID_ATS_TEST) {
			if (ValidatePage2(hwnd)) {
				UCHAR pdgi[] = { 0x16, 0x0c, 0x0e, 0x04 }; // pdgi
				trxctrl_ats3_command(&g_TrxCtrl, &s_SndModem, 1 /* morse echo */, pdgi, 4);
			}
			return TRUE;
		}
#ifdef WIN32_PLATFORM_PSPC
		else if (LOWORD(wParam) == ID_NEXT_PAGE) {
			//FIXME next page
			PropSheet_SetCurSel(GetParent(hwnd), 0, 0);
			return TRUE;
		}
#endif /* WIN32_PLATFORM_PSPC */
		break;
	}
	}

	res = dlggen_sheetproc(hwnd, uMsg, wParam, lParam);
	if (res >= 0)
		return res;

    return FALSE;
}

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
			DWORD dwStyle = GetWindowLong(hWndTab, GWL_STYLE) |  TCS_BUTTONS | TCS_FLATBUTTONS;
			SetWindowLong(hWndTab, GWL_STYLE, dwStyle);
			TabCtrl_SetExtendedStyle(hWndTab, TCS_EX_FLATSEPARATORS);
		}
#endif /* _WIN32_WCE */
#ifdef _WIN32_WCE
#ifndef WIN32_PLATFORM_PSPC
		{
			RECT rect;
			int  x, y;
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
		break;
	}
#ifdef WIN32_PLATFORM_PSPC
case PSCB_GETVERSION:
		return COMCTL32_VERSION;
#endif /* WIN32_PLATFORM_PSPC */
	}

	return 0;
}

BOOL trxctrl_edit()
{
    PROPSHEETPAGE	psp[2];
    PROPSHEETHEADER psh;
	DlgTemplate		tmpl, tmpl2;
	TrxCtrl			copyTrxCtrl;
	int x		   = 5;
	int y		   = 5;
	int linewidth  = 130;
	int lineheight = 12;
	int lineinc    = 14;
	int i;
	BOOL bRes;

	// Save backup of configuration values. Will be reset on cancel.
	trxctrl_copy(&copyTrxCtrl, &g_TrxCtrl);

	dlggen_create(&tmpl, _T("Transceiver Control Setup"), DLGGEN_TAB_STYLE, DLGGEN_TAB_STYLE_EX,
		CW_USEDEFAULT, CW_USEDEFAULT, 10, 10, _T("Tahoma"), 8);
	tmpl.nEntries      = 1;
	tmpl.nEntryFirstID = ID_ATS_TONE_EDIT;
	tmpl.pData		   = (void*)&copyTrxCtrl;

	dlggen_add_button(&tmpl, _T("No control (VOX)"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON,
		0, x, y, linewidth, lineheight, ID_TRXCTRL_NONE);
	y += lineinc;
	dlggen_add_button(&tmpl, _T("PTT by tone"), WS_CHILD | WS_VISIBLE | WS_DISABLED | WS_TABSTOP | BS_AUTORADIOBUTTON,
		0, x, y, linewidth, lineheight, ID_TRXCTRL_NONE + TRXCTRL_TONE);
	y += lineinc;
	dlggen_add_button(&tmpl, _T("PTT by COM (DTR,RTS)"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON,
		0, x, y, linewidth, lineheight, ID_TRXCTRL_NONE + TRXCTRL_COM);
	y += lineinc;
	dlggen_add_combobox(&tmpl, _T(""), WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|CBS_DROPDOWNLIST,
		0, x + 20, y, 50, 100, ID_COMBO_COM);
	y += lineinc;
	dlggen_add_button(&tmpl, _T("ATS3/BELL202"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON,
		0, x, y, linewidth - 30, lineheight, ID_TRXCTRL_NONE + TRXCTRL_ATS3_BELL202);
	if (! s_bIsSmartPhone)
		dlggen_add_button(&tmpl, _T("Test ATS3"), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
			0, x + linewidth - 25, y, 50, 12, ID_ATS_TEST);
	y += lineinc;
	dlggen_add_button(&tmpl, _T("ATS3/MANCHESTER"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON,
		0, x, y, linewidth, lineheight, ID_TRXCTRL_NONE + TRXCTRL_ATS3_MANCHESTER);
	y += lineinc;
	dlggen_add_static(&tmpl, _T("Offset [Hz]:"), WS_CHILD | WS_VISIBLE, 0,
		x + 20, y + 2, 45, lineheight, ID_ATS_TONE_LABEL);
	dlggen_add_edit_box(&tmpl, _T(""), DLGGEN_ENTRY_STYLE | ES_RIGHT, DLGGEN_ENTRY_STYLE_EX,
		x + 65, y, 10, 10, ID_ATS_TONE_EDIT);
/*
	dlggen_add_edit_box(&tmpl, _T(""), DLGGEN_ENTRY_STYLE, DLGGEN_ENTRY_STYLE_EX,
		x, y, linewidth - 20, lineheight, ID_ATS_TONE_EDIT);
	dlggen_add_component(&tmpl, UPDOWN_CLASS, _T(""), 
		WS_VISIBLE | UDS_AUTOBUDDY | UDS_ALIGNRIGHT | UDS_ARROWKEYS | UDS_SETBUDDYINT, 0,
		linewidth - 20, y, 20, lineheight, ID_ATS_TONE_SPIN);
*/

	dlggen_create(&tmpl2, _T("Timing"), DLGGEN_TAB_STYLE, DLGGEN_TAB_STYLE_EX,
		CW_USEDEFAULT, CW_USEDEFAULT, 10, 10, _T("Tahoma"), 8);
	tmpl2.nEntries	    = 6;
	tmpl2.nEntryFirstID = ID_TXDELAY;
	tmpl2.pData		    = (void*)&copyTrxCtrl;
	i = 0;
	dlggen_add_static(&tmpl2, _T("TX delay [msec]"),
		WS_CHILD | WS_VISIBLE | SS_RIGHT, 0, 2, 2 + i * 12, 90, 10, ID_LABEL + i);
	dlggen_add_edit_box(&tmpl2, _T(""), DLGGEN_ENTRY_STYLE | ES_NUMBER | ES_RIGHT, DLGGEN_ENTRY_STYLE_EX,
		94, 2 + i * 12, 10, 10, ID_TXDELAY);
	++ i;
	dlggen_add_static(&tmpl2, _T("TX tail [msec]"),
		WS_CHILD | WS_VISIBLE | SS_RIGHT, 0, 2, 2 + i * 12, 90, 10, ID_LABEL + i);
	dlggen_add_edit_box(&tmpl2, _T(""), DLGGEN_ENTRY_STYLE | ES_NUMBER | ES_RIGHT, DLGGEN_ENTRY_STYLE_EX,
		94, 2 + i * 12, 10, 10, ID_TXTAIL);
	i += 2;
	dlggen_add_static(&tmpl2, _T("ATS3 preamble [msec]"),
		WS_CHILD | WS_VISIBLE | SS_RIGHT, 0, 2, 2 + i * 12, 90, 10, ID_LABEL + i);
	dlggen_add_edit_box(&tmpl2, _T(""), DLGGEN_ENTRY_STYLE | ES_NUMBER | ES_RIGHT, DLGGEN_ENTRY_STYLE_EX,
		94, 2 + i * 12, 10, 10, ID_ATS3PREAMBLE);
	++ i;
	dlggen_add_static(&tmpl2, _T("ATS3 postamble [msec]"),
		WS_CHILD | WS_VISIBLE | SS_RIGHT, 0, 2, 2 + i * 12, 90, 10, ID_LABEL + i);
	dlggen_add_edit_box(&tmpl2, _T(""), DLGGEN_ENTRY_STYLE | ES_NUMBER | ES_RIGHT, DLGGEN_ENTRY_STYLE_EX,
		94, 2 + i * 12, 10, 10, ID_ATS3POSTAMBLE);
	++ i;
	dlggen_add_static(&tmpl2, _T("ATS3 PSK31 delay [msec]"),
		WS_CHILD | WS_VISIBLE | SS_RIGHT, 0, 2, 2 + i * 12, 90, 10, ID_LABEL + i);
	dlggen_add_edit_box(&tmpl2, _T(""), DLGGEN_ENTRY_STYLE | ES_RIGHT, DLGGEN_ENTRY_STYLE_EX,
		94, 2 + i * 12, 10, 10, ID_ATS3PSK31DELAY);
	++ i;
	dlggen_add_static(&tmpl2, _T("ATS3 PSK63 delay [msec]"),
		WS_CHILD | WS_VISIBLE | SS_RIGHT, 0, 2, 2 + i * 12, 90, 10, ID_LABEL + i);
	dlggen_add_edit_box(&tmpl2, _T(""), DLGGEN_ENTRY_STYLE | ES_RIGHT, DLGGEN_ENTRY_STYLE_EX,
		94, 2 + i * 12, 10, 10, ID_ATS3PSK63DELAY);
	++ i;
	if (! s_bIsSmartPhone)
		dlggen_add_button(&tmpl2, _T("Test ATS3"), WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0,
			0, 5 + i * 12, 50, 12, ID_ATS_TEST);

	memset(psp, 0, sizeof(psp));

    psp[0].dwSize		= sizeof(PROPSHEETPAGE);
    psp[0].dwFlags		= PSP_DLGINDIRECT | PSP_USETITLE;
    psp[0].hInstance	= g_hInst;
	psp[0].pResource	= tmpl.pTemplate;
	psp[0].pszTitle		= _T("TRX Control");
    psp[0].pfnDlgProc	= trxctrl_dlgproc;
	psp[0].lParam 		= (LPARAM)&tmpl;

    psp[1].dwSize		= sizeof(PROPSHEETPAGE);
    psp[1].dwFlags		= PSP_DLGINDIRECT | PSP_USETITLE;
    psp[1].hInstance	= g_hInst;
	psp[1].pResource	= tmpl2.pTemplate;
	psp[1].pszTitle		= _T("Timing");
    psp[1].pfnDlgProc	= TimingDlgProc;
	psp[1].lParam 		= (LPARAM)&tmpl2;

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
    psh.pszCaption		= (LPCTSTR)_T("PocketDigi - TRX control");
    psh.nPages			= sizeof(psp) / sizeof(PROPSHEETPAGE);
    psh.ppsp			= (LPCPROPSHEETPAGE) &psp;
	psh.pfnCallback		= PropSheetCallback;

    bRes = PropertySheet(&psh) == IDOK;
	ResetIdleCounter();
	return bRes;
}

void trxctrl_ptt(TrxCtrl *pCtrl, BOOL bOn)
{
	if (pCtrl->nType != TRXCTRL_COM)
		return;

	if (bOn) {
		if (pCtrl->hCOM == 0) {
			TCHAR  buf[128];
			_stprintf(buf, _T("COM%d:"), pCtrl->nCOM);

			pCtrl->hCOM = CreateFile(buf, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
			if (pCtrl->hCOM == INVALID_HANDLE_VALUE) {
				MessageBox(0, _T("Cannot open serial line"), _T("PocketDigi Error"), MB_OK);
				pCtrl->hCOM = 0;
			} else {
				DCB	dcb;
				long errors;
				GetCommState(pCtrl->hCOM, &dcb);
				dcb.BaudRate			= CBR_1200;
				dcb.ByteSize			= 8;
				dcb.Parity				= NOPARITY;
				dcb.StopBits			= ONESTOPBIT;
				dcb.fOutxCtsFlow		= FALSE;
				dcb.fOutxDsrFlow		= FALSE;
				dcb.fDsrSensitivity		= FALSE;
				dcb.fTXContinueOnXoff	= FALSE;
				dcb.fInX				= 0;
				dcb.fOutX				= 0;
				dcb.fDtrControl			= DTR_CONTROL_DISABLE;
				dcb.fRtsControl			= RTS_CONTROL_DISABLE;
				dcb.fAbortOnError		= FALSE;
				if (! SetCommState(pCtrl->hCOM, &dcb))
					MessageBox(0, _T("Cannot SetCommState"), _T("PocketDigi Error"), MB_OK);
				if (! ClearCommError(pCtrl->hCOM, &errors, 0))
					MessageBox(0, _T("Cannot ClearCommError"), _T("Error"), MB_OK);
				if (! EscapeCommFunction(pCtrl->hCOM, SETDTR))
					MessageBox(0, _T("Cannot EscapeCommFunction(SETDTR)"), _T("Error"), MB_OK);
				EscapeCommFunction(pCtrl->hCOM, SETRTS);
			}
		}
	} else {
		EscapeCommFunction(pCtrl->hCOM, CLRDTR);
		EscapeCommFunction(pCtrl->hCOM, CLRRTS);
		CloseHandle(pCtrl->hCOM);
		pCtrl->hCOM = 0;
	}
}

void trxctrl_txdelay(TrxCtrl *pCtrl, SndModem *pModem)
{
	int nLen = pCtrl->nTxDelay << 3;
	int nChunk;
	if (nLen == 0)
		return;
	while (nLen > 0) {
		nChunk = (nLen > 1024) ? 1024 : nLen;
		memset(pModem->pOutBuf, 0, nChunk << 1);
		sndmodem_write(pModem, pModem->pOutBuf, nChunk);
		nLen -= nChunk;
	}
}

void trxctrl_txtail(TrxCtrl *pCtrl, SndModem *pModem)
{
	int nLen = pCtrl->nTxTail << 3;
	int nChunk;
	if (nLen == 0)
		return;
	while (nLen > 0) {
		nChunk = (nLen > 1024) ? 1024 : nLen;
		memset(pModem->pOutBuf, 0, nChunk << 1);
		sndmodem_write(pModem, pModem->pOutBuf, nChunk);
		nLen -= nChunk;
	}
}

void trxctrl_txpreamble(TrxCtrl *pCtrl, SndModem *pModem)
{
	if (pCtrl->nType == TRXCTRL_ATS3_MANCHESTER) {
		// Add smooth transition to zero
		int  nMillisecs          = pCtrl->nAts3Preamble;
		int  iRaisedCosLength    = 0;
		UINT iRaisedCosIncrement = 0;
/*
		if (nMillisecs >= 128) {
			iRaisedCosLength    = 512; // 64 msec
			iRaisedCosIncrement = 0x00400000;
		} else 
*/
		if (nMillisecs >= 90) {
			iRaisedCosLength    = 256; // 32 msec
			iRaisedCosIncrement = 0x00800000;
		} else if (nMillisecs >= 45) {
			iRaisedCosLength    = 128; // 16 msec
			iRaisedCosIncrement = 0x01000000;
		}
		if (iRaisedCosLength > 0) {
			UINT iRaisedCosPhase  = 0xC0000000;
			int  i, raisedcos, val;
			for (i = 0; i < iRaisedCosLength; i += 8) {
				pModem->pOutBuf[i    ] =      0;
				pModem->pOutBuf[i + 1] =  23162; // sin(PI/4)
				pModem->pOutBuf[i + 2] =  32767; // sin(PI/2)
				pModem->pOutBuf[i + 3] =  23162; // sin(PI/4)
				pModem->pOutBuf[i + 4] =      0;
				pModem->pOutBuf[i + 5] = -23162; // sin(PI/4)
				pModem->pOutBuf[i + 6] = -32767; // sin(PI/2)
				pModem->pOutBuf[i + 7] = -23162; // sin(PI/4)
			}
			for (i = 0; i < iRaisedCosLength; ++ i, iRaisedCosPhase += iRaisedCosIncrement) {
				raisedcos = (int)mixer_osc_16(iRaisedCosPhase) + 32767;
				val = (((int)pModem->pOutBuf[i]) * raisedcos) >> 16;
				if (val > 32767)
					val = 32767;
				else if (val < -32767)
					val = -32767;
				pModem->pOutBuf[i] = (short)val;
			}
			sndmodem_write(pModem, pModem->pOutBuf, iRaisedCosLength);
			nMillisecs -= iRaisedCosLength >> 3;
		}
		sndmodem_write_manchester_pause(pModem, nMillisecs << 3);
	} else if (pCtrl->nType == TRXCTRL_ATS3_BELL202)
		sndmodem_write_bell202_pause(pModem, pCtrl->nAts3Preamble << 3);
}

void trxctrl_txpostamble(TrxCtrl *pCtrl, SndModem *pModem)
{
	if (pCtrl->nType == TRXCTRL_ATS3_MANCHESTER) {
		// Add smooth transition to zero
		int  nMillisecs          = pCtrl->nAts3Postamble;
		int  iRaisedCosLength    = 0;
		UINT iRaisedCosIncrement = 0;
/*
		if (nMillisecs >= 128) {
			iRaisedCosLength    = 512; // 64 msec
			iRaisedCosIncrement = 0x00400000;
		} else 
*/
		if (nMillisecs >= 90) {
			iRaisedCosLength    = 256; // 32 msec
			iRaisedCosIncrement = 0x00800000;
		} else if (nMillisecs >= 45) {
			iRaisedCosLength    = 128; // 16 msec
			iRaisedCosIncrement = 0x01000000;
		}
		sndmodem_write_manchester_pause(pModem, (nMillisecs << 3) - iRaisedCosLength);
		if (iRaisedCosLength > 0) {
			UINT iRaisedCosPhase  = 0x40000000;
			int  i, raisedcos, val;
			for (i = 0; i < iRaisedCosLength; i += 4) {
				int sign = pModem->bManchesterPrevValueOut ? -1 : 1;
				pModem->pOutBuf[i]     = 0;
				pModem->pOutBuf[i + 1] = sign * 23162; // sin(PI/4)
				pModem->pOutBuf[i + 2] = sign * 32767; // sin(PI/2)
				pModem->pOutBuf[i + 3] = sign * 23162; // sin(PI/4)
				pModem->bManchesterPrevValueOut = ! pModem->bManchesterPrevValueOut;
			}
			for (i = 0; i < iRaisedCosLength; ++ i, iRaisedCosPhase += iRaisedCosIncrement) {
				raisedcos = (int)mixer_osc_16(iRaisedCosPhase) + 32767;
				val = (((int)pModem->pOutBuf[i]) * raisedcos) >> 16;
				if (val > 32767)
					val = 32767;
				else if (val < -32767)
					val = -32767;
				pModem->pOutBuf[i] = (short)val;
			}
			sndmodem_write(pModem, pModem->pOutBuf, iRaisedCosLength);
			nMillisecs -= iRaisedCosLength >> 3;
		}
	} else if (pCtrl->nType == TRXCTRL_ATS3_BELL202)
		sndmodem_write_bell202_pause(pModem, pCtrl->nAts3Postamble << 3);
}

void trxctrl_txgap(TrxCtrl *pCtrl, SndModem *pModem)
{
	const nGap = 800; // 100msec
	if (pCtrl->nType == TRXCTRL_ATS3_MANCHESTER)
		sndmodem_write_manchester_pause(pModem, nGap);
	else if (pCtrl->nType == TRXCTRL_ATS3_BELL202)
		sndmodem_write_bell202_pause(pModem, nGap);
}

void trxctrl_ats3_start_bpsk(TrxCtrl *pCtrl, SndModem *pModem, int offset)
{
	UCHAR data[2];
	int f, g;
	offset -= pCtrl->nAts3FreqOffset;
	if (offset < 0)
		offset += (10000 << FREQ_FRAC_BITS);
	f = (offset + (1 << (FREQ_FRAC_BITS - 1))) >> FREQ_FRAC_BITS;
	if (f >= 10000)
		f = 0;
	g = f % 100;
	data[0] = ((g / 10) << 4) + (g % 10);
	g = f / 100;
	data[1] = ((g / 10) << 4) + (g % 10);

	pCtrl->nAts3Bits = 3;
	if (pCtrl->nType == TRXCTRL_ATS3_MANCHESTER) {
		sndmodem_write_manchester_frame(pModem, 4 /* command */, data, 2);
		sndmodem_write_manchester_pause(pModem, 8); // at least two idle symbols before modulation may begin
	} else {
		sndmodem_write_bell202_frame(pModem, 4 /* command */, data, 2);
		sndmodem_write_bell202_pause(pModem, 5); // at least two idle symbols before modulation may begin
	}
}

static int ATS3_TONE_SPACING[] =
{
	 125, //   7.8125
	 128, //   8.000
	 172, //  10.766
	 250, //  15.625
	 256, //  16.000
	 345, //  21.533
	 500, //  31.250
	1000, //  62.500
	2000, // 125.000
	2720, // 170.000
	3200, // 200.000
};

void trxctrl_ats3_start_mfsk(TrxCtrl *pCtrl, SndModem *pModem, int offset, int tonespacing)
{
	UCHAR data[3];
	int i, f, g;

	offset -= pCtrl->nAts3FreqOffset;
	if (offset < 0)
		offset += (10000 << FREQ_FRAC_BITS);
	f = (offset + (1 << (FREQ_FRAC_BITS - 1))) >> FREQ_FRAC_BITS;
	if (f >= 10000)
		f = 0;
	g = f % 100;
	data[0] = ((g / 10) << 4) + (g % 10);
	g = f / 100;
	data[1] = ((g / 10) << 4) + (g % 10);

	data[2] = 0;
	for (i = 0; i < sizeof(ATS3_TONE_SPACING) / sizeof(int); ++ i)
		if (tonespacing == ATS3_TONE_SPACING[i]) {
			data[2] = i;
			break;
		}

	pCtrl->nAts3Bits = 6;
	if (pCtrl->nType == TRXCTRL_ATS3_MANCHESTER) {
		sndmodem_write_manchester_frame(pModem, 5 /* command */, data, 3);
		sndmodem_write_manchester_pause(pModem, 8);  // at least two idle symbols before modulation may begin
	} else if (pCtrl->nType == TRXCTRL_ATS3_BELL202) {
		sndmodem_write_bell202_frame(pModem, 5 /* command */, data, 3);
		sndmodem_write_bell202_pause(pModem, 5);  // at least two idle symbols before modulation may begin
	}
}

void trxctrl_ats3_sendtone(TrxCtrl *pCtrl, SndModem *pModem, int iTone, int length)
{
	if (pCtrl->nType == TRXCTRL_ATS3_MANCHESTER) {
		sndmodem_write_manchester_async(pModem, (USHORT)((1 << (pCtrl->nAts3Bits - 1)) | iTone), pCtrl->nAts3Bits); // symbol, 160 thirds
		sndmodem_write_manchester_pause(pModem, length - ((pCtrl->nAts3Bits + 2) << 2));
	} else if (pCtrl->nType == TRXCTRL_ATS3_BELL202) {
		sndmodem_write_bell202_async(pModem, (USHORT)((1 << (pCtrl->nAts3Bits - 1)) | iTone), pCtrl->nAts3Bits); // symbol, 160 thirds
		sndmodem_write_bell202_pause_thirds(pModem, length * 3 - 160);
	}
}

void trxctrl_ats3_endtx(TrxCtrl *pCtrl, SndModem *pModem)
{
	if (pCtrl->nAts3Bits == 0)
		return; // No TX is running
	if (pCtrl->nType == TRXCTRL_ATS3_MANCHESTER) {
		sndmodem_write_manchester_pause(pModem, 20);   // wait a bit before sending TX stop
		sndmodem_write_manchester_async(pModem, 0, pCtrl->nAts3Bits); // stop TX
//		sndmodem_write_manchester_pause(pModem, 20);   // wait a bit before sending TX stop
//		sndmodem_write_manchester_async(pModem, 0, pCtrl->nAts3Bits); // again to be sure it falls off
	} else if (pCtrl->nType == TRXCTRL_ATS3_BELL202) {
		sndmodem_write_bell202_pause(pModem, 20);   // wait a bit before sending TX stop
		sndmodem_write_bell202_async(pModem, 0, pCtrl->nAts3Bits); // stop TX
//		sndmodem_write_bell202_pause(pModem, 20);   // wait a bit before sending TX stop
//		sndmodem_write_bell202_async(pModem, 0, pCtrl->nAts3Bits); // again to be sure it falls off
	}
	pCtrl->nAts3Bits = 0;
}

BOOL trxctrl_ats3_command(TrxCtrl *pCtrl, SndModem *pModem, int nCommand, UCHAR *pData, int nLen)
{
	if (pModem->hWaveOut != 0 || (pCtrl->nType != TRXCTRL_ATS3_MANCHESTER && pCtrl->nType != TRXCTRL_ATS3_BELL202))
		return FALSE;

	s_bEnableMenuUpdate = FALSE;
	sndmodem_stop_recording(pModem, TRUE);
	sndmodem_start_playing(pModem, TRUE);
	trxctrl_txdelay(pCtrl, pModem);
	trxctrl_txpreamble(pCtrl, pModem);
	if (pCtrl->nType == TRXCTRL_ATS3_MANCHESTER)
		sndmodem_write_manchester_frame(pModem, (UCHAR)nCommand, pData, nLen);
	else if (pCtrl->nType == TRXCTRL_ATS3_BELL202)
		sndmodem_write_bell202_frame(pModem, (UCHAR)nCommand, pData, nLen);
	trxctrl_txpostamble(pCtrl, pModem);
	trxctrl_txtail(pCtrl, pModem);
	sndmodem_tx_flush(pModem);
	return TRUE;
}
