#include "dxinfo.h"
#include "qsodata.h"
#include "dlggen.h"
#include "main.h"
#include <math.h>
#include "../resource.h"
#include "../misc/winsupport.h"

extern HINSTANCE	g_hInst;
extern HWND			s_hWndMain;

#define ID_VALUE 100

DxInfo* dxinfo_new(StnInfo *pStation)
{
	DxInfo *info = (DxInfo*)malloc(sizeof(DxInfo));
	if (info == 0)
		return 0;
	dxinfo_init(info, pStation);
	return info;
}

void dxinfo_free(DxInfo *info)
{
	dxinfo_destroy(info);
	free(info);
}

BOOL dxinfo_init(DxInfo *info, StnInfo *pStation)
{
	HRSRC	hResource;
	HGLOBAL hResourceLoaded;
	memset(info, 0, sizeof(DxInfo));
    hResource = FindResource(g_hInst, MAKEINTRESOURCE(IDR_DXCCDATA), RT_RCDATA);
    if (! hResource)
        return FALSE;
    hResourceLoaded = LoadResource(g_hInst, hResource);
    if (! hResourceLoaded)
        return FALSE;
	info->pDXCCHeader = (DXCCHeader*)LockResource(hResourceLoaded);
    info->nDXCCSize   = SizeofResource(g_hInst, hResource);

	if (! LocatorToLatitudeLongitude(pStation->strLoc, &info->fMyLatitude, &info->fMyLongitude)) {
		DXCCItem *pItem = dxccdb_lookup(info->pDXCCHeader, pStation->strCall);
		if (pItem == 0) {
			info->fMyLatitude  = 0.0f;
			info->fMyLongitude = 0.0f;
		} else {
			info->fMyLatitude  = ((float)pItem->m_iLatitude)  / 128.0f;
			info->fMyLongitude = ((float)pItem->m_iLongitude) / 128.0f;
		}
	}

	return TRUE;
}

void dxinfo_destroy(DxInfo *info)
{
	memset(info, 0, sizeof(DxInfo));
}

LPCTSTR GetString(const void *pData, int idx, TCHAR *buf)
{
	char *src = 0;
	TCHAR *dst = buf;
	if (idx == 0)
		return _T("");
	src = (char*)pData + idx;
	while (*src != 0)
		*dst ++ = *src ++;
	*dst = 0;
	return buf;
}

static void EatZeros(TCHAR *str)
{
	int len = _tcslen(str) - 1;
	if (_tcschr(str, '.') == 0)
		return;
	while (len > 0 && str[len] == '0') {
		str[len] = 0;
		-- len;
	}
	if (len > 0 && str[len] == '.') {
		str[len] = 0;
		-- len;
	}
}

static void FormatNumber(TCHAR *buf, float f)
{
	_stprintf(buf, _T("%f"), f);
	EatZeros(buf);
}

extern void AddString(HWND hwnd, TCHAR *str);

INT_PTR CALLBACK dxinfo_dlgproc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	DlgTemplate	  *tmpl   = (uMsg == WM_INITDIALOG) ? (DlgTemplate*)lParam : (DlgTemplate*)GetWindowLong(hwnd, GWL_USERDATA);
	DxInfo		  *dxinfo = (tmpl == 0) ? 0 : (DxInfo*)tmpl->pData;
	int res;

	if (uMsg == WM_INITDIALOG && dxinfo != 0) {
		HWND  hWnd = GetDlgItem(hwnd, ID_VALUE);
		const DXCCItem *pItem = dxccdb_lookup(dxinfo->pDXCCHeader, dxinfo->pQSO->strCall);
		TCHAR buf[4096];
		TCHAR buf2[4096];
		float fLatitude, fLongitude;
		if (! LocatorToLatitudeLongitude(dxinfo->pQSO->strLoc, &fLatitude, &fLongitude)) {
			if (pItem == 0) {
				fLatitude  = 0.0f;
				fLongitude = 0.0f;
			} else {
				fLatitude  = ((float)pItem->m_iLatitude)  / 128.0f;
				fLongitude = ((float)pItem->m_iLongitude) / 128.0f;
			}
		}

		if (pItem == 0) {
			_stprintf(buf, _T("Invalid call:\t%s"), dxinfo->pQSO->strCall);
			AddString(hWnd, buf);
		} else {
			_stprintf(buf, _T("Call:\t\t%s"), dxinfo->pQSO->strCall);
			AddString(hWnd, buf);
			_stprintf(buf, _T(""));
			AddString(hWnd, buf);
	//		_stprintf(buf, _T("DXCCPrefix:%s\r\n"), GetString(dxinfo->pDXCCHeader, pItem->m_iDXCCPrefix));
	//		AddString(hWnd, buf);
	//		_stprintf(buf, _T("DXCCSearch:%s\r\n"), GetString(dxinfo->pDXCCHeader, pItem->m_iDXCCSearch));
	//		AddString(hWnd, buf);
	//		_stprintf(buf, _T("PrefixList:%s\r\n"), GetString(dxinfo->pDXCCHeader, pItem->m_iPrefixList));
	//		AddString(hWnd, buf);
			_stprintf(buf, _T("DXCC Entity:\t%s"), GetString(dxinfo->pDXCCHeader, pItem->m_iDXCCName, buf2));
			AddString(hWnd, buf);
			if (pItem->m_iDXCCName != pItem->m_iLocation) {
				_stprintf(buf, _T("Location:\t\t%s"), GetString(dxinfo->pDXCCHeader, pItem->m_iLocation, buf2));
				AddString(hWnd, buf);
			}
			_stprintf(buf, _T("Continent:\t%s"), GetContinentString((Continent)pItem->m_iContinent));
			AddString(hWnd, buf);
			_stprintf(buf, _T("CQZone:\t\t%d"), pItem->m_iCQZone);
			AddString(hWnd, buf);
			_stprintf(buf, _T("ITUZone:\t\t%d"), pItem->m_iITUZone);
			AddString(hWnd, buf);
			if (pItem->m_iIOTA != 0) {
				_stprintf(buf, _T("IOTA:\t\t%s-%03d"), GetContinentString((Continent)(pItem->m_iIOTA >> 8)), pItem->m_iIOTA & 0xff);
				AddString(hWnd, buf);
			}
			FormatNumber(buf2, (float)pItem->m_iTimeZone / 4.0f);
			_stprintf(buf, _T("TimeZone:\t%s"), buf2);
			AddString(hWnd, buf);
			FormatNumber(buf2, (fLatitude > 0) ? fLatitude : - fLatitude);
			_stprintf(buf, _T("Latitude:\t\t%s%c"), buf2, (fLatitude > 0) ? 'N' : 'S');
			AddString(hWnd, buf);
			FormatNumber(buf2, (fLongitude > 0) ? fLongitude : - fLongitude);
			_stprintf(buf, _T("Longitude:\t%s%c"), buf2, (fLongitude > 0) ? 'E' : 'W');
			AddString(hWnd, buf);
			_stprintf(buf, _T(""));
			AddString(hWnd, buf);
		}
		if (fLatitude != 0 && fLongitude != 0 && dxinfo->fMyLatitude != 0 && dxinfo->fMyLongitude != 0) {
			float fDistance, fBearing;
			CalculateBearingAndDistance(dxinfo->fMyLatitude, dxinfo->fMyLongitude, fLatitude, fLongitude, 
				&fDistance, &fBearing);
			_stprintf(buf, _T("Distance:\t\t%d km"), (int)(fDistance + 0.5f));
			AddString(hWnd, buf);
			_stprintf(buf, _T("Bearing:\t\t%d °"), (int)(fBearing + 0.5f));
			AddString(hWnd, buf);
		}
		SendMessage(hWnd, EM_SETSEL, -1, 0);
	}

	if (uMsg == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)) {
		EndDialog(hwnd, LOWORD(wParam) == IDOK);
		return 0;
	}

	if (uMsg == WM_SIZE) {
		RECT rectWnd, rectValue;
		HWND hWndValue = GetDlgItem(hwnd, ID_VALUE);
		GetClientRect(hwnd,		 &rectWnd);
		GetWindowRect(hWndValue, &rectValue);
		ScreenToClient(hwnd, (LPPOINT)(&rectValue.left));
		ScreenToClient(hwnd, (LPPOINT)(&rectValue.right));
#ifdef WIN32_PLATFORM_PSPC
		MoveWindow(hWndValue, -1, rectValue.top, rectWnd.right + 2,
			rectWnd.bottom - rectValue.top + 1, TRUE);
#else /* WIN32_PLATFORM_PSPC */
		MoveWindow(hWndValue, rectValue.left, rectValue.top,
			rectWnd.right  - (rectValue.left << 1), 
			rectWnd.bottom - rectValue.top
#ifdef _WIN32_WCE
				- 2
#else _WIN32_WCE
				- rectValue.left - 35
#endif /* _WIN32_WCE */
			, TRUE);
#endif /* WIN32_PLATFORM_PSPC */
#ifndef _WIN32_WCE
		{
			HWND hWndOK		= GetDlgItem(hwnd, IDOK);
			HWND hWndCancel = GetDlgItem(hwnd, IDCANCEL);
			RECT rectButton;
			GetWindowRect(hWndOK, &rectButton);
			ScreenToClient(hwnd, (LPPOINT)(&rectButton.left));
			ScreenToClient(hwnd, (LPPOINT)(&rectButton.right));
			MoveWindow(hWndCancel, 
				rectWnd.right - rectValue.left - (rectButton.right - rectButton.left), 
				rectWnd.bottom - rectValue.left - (rectButton.bottom - rectButton.top),
				rectButton.right - rectButton.left, 
				rectButton.bottom - rectButton.top, TRUE);
			MoveWindow(hWndOK, 
				rectWnd.right - 3 * rectValue.left - 2 * (rectButton.right - rectButton.left),
				rectWnd.bottom - rectValue.left - (rectButton.bottom - rectButton.top),
				rectButton.right - rectButton.left, 
				rectButton.bottom - rectButton.top, TRUE);
		}
#endif /* _WIN32_WCE */
		return 0;
	}

	res = dlggen_dlgproc(hwnd, uMsg, wParam, lParam);
	if (res >= 0)
		return res;

    return FALSE;
}

#define RESULT_STYLE	(WS_CHILD | WS_VISIBLE | /* WS_TABSTOP | */ ES_AUTOHSCROLL | ES_AUTOVSCROLL | ES_MULTILINE) // | ES_READONLY)
#define RESULT_STYLE_EX	(WS_EX_STATICEDGE)

BOOL dxinfo_show(HWND hWndParent, DxInfo *info, QsoInfo *pQSO)
{
	DlgTemplate tmpl;
	dlggen_create(&tmpl, _T("DX Info"), DLGGEN_WINDOW_STYLE, DLGGEN_WINDOW_STYLE_EX,
		CW_USEDEFAULT, CW_USEDEFAULT, 137, 170, _T("Tahoma"), 8);
	dlggen_add_edit_box(&tmpl, _T(""), RESULT_STYLE, RESULT_STYLE_EX, 2, 2, 133, 100, ID_VALUE);
	dlggen_add_okcancel(&tmpl);
	info->pQSO = pQSO;
	tmpl.pData = info;
	return dlggen_dialog_box(&tmpl, g_hInst, hWndParent, dxinfo_dlgproc) == IDOK;
}

BOOL dxinfo_show_current(HWND hWndParent, DxInfo *info)
{
	Trx *pChannel = (s_iChannelActive == -1) ? 0 : s_aChannels[s_iChannelActive];
	return (pChannel == 0) ? FALSE : dxinfo_show(hWndParent, info, pChannel->pQso);
}
