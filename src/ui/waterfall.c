/*
 * Waterfall Spectrum Analyzer Widget
 * Copyright (C) 2001,2002,2003 Tomi Manninen <oh2bns@sral.fi>
 *
 * Based on the Spectrum Widget by Thomas Sailer <sailer@ife.ee.ethz.ch>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public
 * License along with this library; if not, write to the
 * Free Software Foundation, Inc., 59 Temple Place - Suite 330,
 * Boston, MA 02111-1307, USA.
 */

#include "misc/winsupport.h"
#include "waterfall.h"
#include "ColorTable.h"

#ifdef _WIN32_WCE
#ifdef WIN32_PLATFORM_PSPC
#include "platform/wm_shell_compat.h"
#endif /* WIN32_PLATFORM_PSPC */
#endif /* _WIN32_WCE */

#include "misc/int_fft.h"

#include "resource.h"

#define	RULER_HEIGHT	(14)
#define	RULER_WIDTH		(28)
#define LABEL_WIDTH		(6)
#define LABEL_HEIGHT	(8)

/// Forward reference to the waterfall window procedure
LRESULT CALLBACK waterfall_wndproc(HWND, UINT, WPARAM, LPARAM);

const TBYTE WIN32CLASS_WATERFALL[] = _T("WATERFALL");

/// Register class of the waterfall window
ATOM waterfall_register_class(HINSTANCE hInstance)
{
	WNDCLASS	wc;

	wc.style			= CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc		= (WNDPROC) waterfall_wndproc;
	wc.cbClsExtra		= 0;
	wc.cbWndExtra		= 0;
	wc.hInstance		= hInstance;
	wc.hIcon			= 0;
	wc.hCursor			= LoadCursor(NULL, IDC_ARROW);
	wc.hbrBackground	= (HBRUSH) GetStockObject(WHITE_BRUSH);
	wc.lpszMenuName		= 0;
	wc.lpszClassName	= WIN32CLASS_WATERFALL;

	return RegisterClass(&wc);
}

Waterfall* waterfall_new()
{
	Waterfall *wf = (Waterfall*)malloc(sizeof(Waterfall));
	if (wf == 0)
		return 0;
	if (! waterfall_init(wf)) {
		waterfall_destroy(wf);
		return 0;
	}
	return wf;
}

void waterfall_free(Waterfall *wf)
{
	if (wf == 0)
		return;
	waterfall_destroy(wf);
	free(wf);
}

static BOOL AllocPixbuf(Waterfall *wf, BOOL restart)
{
	RECT		rect;
	int			nWidth, nHeight;
	int			nSize;
	int			nMax;
	BITMAPINFO  bmi;
	HDC			hDC;

	if (! wf->hWnd)
		return FALSE;

	GetClientRect(wf->hWnd, &rect);
	nWidth  = rect.right - rect.left;
	nHeight = rect.bottom - rect.top;
	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		nHeight -= RULER_HEIGHT;
		nSize    = (nHeight * wf->fftlen) >> 1;
	} else {
		nWidth  -= RULER_WIDTH;
		nSize    = (nWidth  * wf->fftlen) >> 1;
	}

	if (restart) {
		if (nSize != wf->pixbufsize)
			wf->pixbuf = (COLORREF*)realloc((void*)wf->pixbuf, nSize * sizeof(COLORREF));
		wf->pixbufptr  = 0;
		wf->pixbufsize = nSize;
		if (wf->pixbuf == 0)
			return FALSE;
		memset(wf->pixbuf, 0, nSize * sizeof(COLORREF));
	} else if (nSize != wf->pixbufsize) {
		COLORREF *pBuf = (COLORREF*)malloc(nSize * sizeof(COLORREF));
		int       nPtr = 0;
		int		  nCopyLen = (wf->pixbufsize > nSize) ? nSize : wf->pixbufsize; // min
		int		  nCopyFirst;
		if (pBuf == 0)
			return FALSE;
		nPtr = wf->pixbufptr - nCopyLen;
		if (nPtr < 0)
			nPtr += wf->pixbufsize;
		nCopyFirst = wf->pixbufsize - nPtr;
		if (nCopyFirst >= nCopyLen) {
			memcpy(pBuf, wf->pixbuf + nPtr, nCopyLen * sizeof(COLORREF));
		} else {
			memcpy(pBuf, wf->pixbuf + nPtr, nCopyFirst * sizeof(COLORREF));
			memcpy(pBuf + nCopyFirst, wf->pixbuf, (nCopyLen - nCopyFirst) * sizeof(COLORREF));
		}
		if (nCopyLen < nSize)
			memset(pBuf + nCopyLen, 0, (nSize - nCopyLen) * sizeof(COLORREF));
		free(wf->pixbuf);
		wf->pixbuf	   = pBuf;
		wf->pixbufptr  = (nCopyLen == nSize) ? 0 : nCopyLen;
		wf->pixbufsize = nSize;
	}

	hDC = GetDC(NULL);

	DeleteObject(wf->hBitmap);
	memset(&bmi, 0, sizeof(BITMAPINFO));
	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		nWidth = ((nWidth + 3) >> 2) << 2;
		nHeight = 1;
	} else
		nWidth = 4;
	bmi.bmiHeader.biSize		= sizeof(bmi.bmiHeader);
	bmi.bmiHeader.biWidth		= nWidth;
	bmi.bmiHeader.biHeight		= nHeight;
	bmi.bmiHeader.biSizeImage   = nWidth * nHeight * 3; 
	bmi.bmiHeader.biPlanes		= 1;
	bmi.bmiHeader.biBitCount	= 24;
	bmi.bmiHeader.biCompression = BI_RGB;
	bmi.bmiHeader.biXPelsPerMeter = 3780;
	bmi.bmiHeader.biYPelsPerMeter = 3780;
	wf->hBitmap = CreateDIBSection(hDC, &bmi, DIB_RGB_COLORS, (void**)&wf->pBitmapBits, NULL, 0);
	memset(wf->pBitmapBits, 0, bmi.bmiHeader.biSizeImage);

	ReleaseDC(NULL, hDC);

	nMax = (wf->config.m_nDirection & WATERFALL_DIR_VERT) ? nWidth : nHeight;
	if ((wf->fftlen >> 1) - wf->ruler_ref_x < nMax)
		wf->ruler_ref_x = (wf->fftlen >> 1) - nMax;
	if (wf->ruler_ref_x < 0)
		wf->ruler_ref_x = 0;

#ifdef WATERFALL_EXPERIMENTAL
	free(wf->m_pFilteredMinima);
	free(wf->m_pFilteredMaxima);
	free(wf->m_pOldValues);
	wf->m_pFilteredMinima = (short*)malloc(wf->m_nFilteredLines * wf->fftlen);
	wf->m_pFilteredMaxima = (short*)malloc(wf->m_nFilteredLines * wf->fftlen);
	wf->m_pOldValues      = (short*)malloc(wf->m_nFilteredLines * wf->fftlen);
#endif /* WATERFALL_EXPERIMENTAL */

	return TRUE;
}

static int GetMultFreqToPos(Waterfall *wf)
{
	switch (wf->fftlen) {
		case WATERFALL_FFTLEN_025: return 2097;
		case WATERFALL_FFTLEN_05:  return 4194;
		case WATERFALL_FFTLEN_0:   return 8389;
		case WATERFALL_FFTLEN_1:   return 16777;
		case WATERFALL_FFTLEN_2:   return 33554;
		case WATERFALL_FFTLEN_4:   return 67109;
	}
	return 0;
}

static int GetMultPosToFreq(Waterfall *wf)
{
	switch (wf->fftlen) {
		case WATERFALL_FFTLEN_025: return 2048000;
		case WATERFALL_FFTLEN_05:  return 1024000;
		case WATERFALL_FFTLEN_0:   return  512000;
		case WATERFALL_FFTLEN_1:   return  256000;
		case WATERFALL_FFTLEN_2:   return  128000;
		case WATERFALL_FFTLEN_4:   return   64000;
	}
	return 0;
}

/// Allocate a ruler bitmap. Paint a ruler in it.
#ifdef WATERFALL_RULER_BUFFERED
static BOOL PrepareRulerBitmap(Waterfall *wf)
{
	BITMAPINFO  bmi;
	HDC			hDC, hDCdesktop;
	int			nWidth, nHeight;

	int			iResolution, iMajorInc, iMinorInc, iFreq;
	int			iTickPosMajorTop, iTickPosMinorTop, iPosTickBottom, iPosText;
	TCHAR		label[8];
	HGDIOBJ		hObjOld, hOldPen, hOldFont;
	POINT		aPoints[3];
	RECT		rect;

	if (! wf->hWnd)
		return FALSE;

	hDCdesktop = GetDC(NULL);
	hDC = CreateCompatibleDC(hDCdesktop);
	ReleaseDC(NULL, hDCdesktop);

	DeleteObject(wf->hBitmapRuler);
	memset(&bmi, 0, sizeof(BITMAPINFO));
	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		nWidth  = (wf->fftlen >> 1) + 32;
		nHeight = RULER_HEIGHT;
	} else {
		nWidth  = RULER_WIDTH + 32;
		nHeight = (wf->fftlen >> 1);
	}
	bmi.bmiHeader.biSize		  = sizeof(bmi.bmiHeader);
	bmi.bmiHeader.biWidth		  = nWidth;
	bmi.bmiHeader.biHeight		  = nHeight;
	bmi.bmiHeader.biSizeImage     = nWidth * nHeight * 3;
	bmi.bmiHeader.biPlanes		  = 1;
	bmi.bmiHeader.biBitCount	  = 24;
	bmi.bmiHeader.biCompression   = BI_RGB;
	bmi.bmiHeader.biXPelsPerMeter = 3780;
	bmi.bmiHeader.biYPelsPerMeter = 3780;
	wf->hBitmapRuler = CreateDIBSection(hDC, &bmi, DIB_RGB_COLORS, (void**)&wf->pBitmapRulerBits, NULL, 0);

	iResolution = GetMultFreqToPos(wf);
	switch (wf->fftlen) {
		case WATERFALL_FFTLEN_025:
			iMajorInc   = 2000;
			iMinorInc   = 200;
			break;
		case WATERFALL_FFTLEN_05:
			iMajorInc   = 1000;
			iMinorInc   = 200;
			break;
		case WATERFALL_FFTLEN_0:
			iMajorInc   = 500;
			iMinorInc   = 100;
			break;
		case WATERFALL_FFTLEN_1:
			iMajorInc   = 200;
			iMinorInc   = 20;
			break;
		case WATERFALL_FFTLEN_2:
			iMajorInc   = 100;
			iMinorInc   = 20;
		break;
		case WATERFALL_FFTLEN_4:
			iMajorInc   = 50;
			iMinorInc   = 10;
			break;
	}

	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) {
			iPosTickBottom   = 0;
			iTickPosMinorTop = 2;
			iTickPosMajorTop = 5;
			iPosText		 = 5;
		} else {
			iPosTickBottom   = RULER_HEIGHT - 1;
			iTickPosMinorTop = RULER_HEIGHT - 3;
			iTickPosMajorTop = RULER_HEIGHT - 6;
			iPosText		 = -2;
		}
	} else {
		if (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) {
			iPosTickBottom   = 0;
			iTickPosMinorTop = 2;
			iTickPosMajorTop = 5;
			iPosText		 = 7;
		} else {
			iPosTickBottom   = RULER_WIDTH - 1;
			iTickPosMinorTop = RULER_WIDTH - 3;
			iTickPosMajorTop = RULER_WIDTH - 6;
			iPosText		 = 0;
		}
	}

	hObjOld  = SelectObject(hDC, wf->hBitmapRuler);
	hOldPen  = SelectObject(hDC, GetStockObject(WHITE_PEN));
	hOldFont = SelectObject(hDC, wf->hFont);
	rect.left = 0; rect.top = 0; rect.right = nWidth; rect.bottom = nHeight;
	FillRect(hDC, &rect, GetStockObject(BLACK_BRUSH));
	SetTextColor(hDC, RGB(255, 255, 255));
	SetBkColor(hDC, RGB(0, 0, 0));

	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		aPoints[0].y = iPosTickBottom;
		aPoints[1].y = iTickPosMinorTop;
	} else {
		aPoints[0].x = iPosTickBottom;
		aPoints[1].x = iTickPosMinorTop;
	}
	for (iFreq = 0; iFreq <= 4001; iFreq += iMinorInc) {
		int iPos = (iFreq * iResolution + (1 << 15)) >> 16;
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
			aPoints[0].x   = iPos;
			aPoints[1].x   = iPos;
		} else {
			iPos = rect.bottom - iPos;
			aPoints[0].y   = iPos;
			aPoints[1].y   = iPos;
		}
		Polyline(hDC, aPoints, 2);
	}

	if (wf->config.m_nDirection & WATERFALL_DIR_VERT)
		aPoints[1].y = iTickPosMajorTop;
	else
		aPoints[1].x = iTickPosMajorTop;
	for (iFreq = 0; iFreq < 4001; iFreq += iMajorInc) {
		int iPos = (iFreq * iResolution + (1 << 15)) >> 16;
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
			aPoints[0].x = iPos;
			aPoints[1].x = iPos;
		} else {
			iPos = rect.bottom - iPos;
			aPoints[0].y = iPos;
			aPoints[1].y = iPos;
		}
		Polyline(hDC, aPoints, 2);
		_stprintf(label, _T("%d"), iFreq);
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT)
			ExtTextOut(hDC, iPos, iPosText, 0, NULL, label, _tcslen(label), NULL);
		else
			ExtTextOut(hDC, iPosText, iPos, 0, NULL, label, _tcslen(label), NULL);
	}

	SelectObject(hDC, hOldPen);
	SelectObject(hDC, hOldFont);
	SelectObject(hDC, hObjOld);
	DeleteDC(hDC);
	return TRUE;
}
#else /* WATERFALL_RULER_BUFFERED */
#define PrepareRulerBitmap(wf) (TRUE)
#endif /* WATERFALL_RULER_BUFFERED */

BOOL waterfall_init(Waterfall *wf)
{
	memset(wf, 0, sizeof(Waterfall));

	if (FALSE) {
		wf->nColorTableLen = 91;
		wf->aColorTable = malloc(wf->nColorTableLen * sizeof(COLORREF));
		CreatePowerColorGradient16bit(wf->aColorTable, wf->nColorTableLen);
	} else {
		wf->nColorTableLen = 6 * 31 + 1;
		wf->aColorTable = malloc(wf->nColorTableLen * sizeof(COLORREF));
		CreatePowerColorGradientSimple(5, wf->aColorTable, wf->nColorTableLen);
	}

	wf->pointer = -1;

	waterfall_load(wf);

	waterfall_set_magnification(wf, wf->config.magnification, FALSE);
	waterfall_set_speed(wf, wf->config.speed);

	wf->inbuf	= malloc(WATERFALL_FFTLEN_MAX * sizeof(short));
	wf->specbuf = malloc(WATERFALL_FFTLEN_MAX * sizeof(short));
	wf->peakbuf = malloc(WATERFALL_FFTLEN_MAX * sizeof(short));
	wf->loudbuf = (int*)malloc(WATERFALL_FFTLEN_MAX * sizeof(UINT));
	memset(wf->inbuf,   0, WATERFALL_FFTLEN_MAX * sizeof(short));
	memset(wf->specbuf, 0, WATERFALL_FFTLEN_MAX * sizeof(short));
	memset(wf->peakbuf, 0, WATERFALL_FFTLEN_MAX * sizeof(short));
	memset(wf->loudbuf, 0, WATERFALL_FFTLEN_MAX * sizeof(UINT));

#ifdef WATERFALL_EXPERIMENTAL
	wf->m_nFilteredLines = 32;
#endif /* WATERFALL_EXPERIMENTAL */

	return TRUE;
}

BOOL waterfall_create(Waterfall *wf, DWORD dwStyle,	
	int x, int y, int nWidth, int nHeight, HWND hWndParent, HANDLE hInstance)
{
	wf->hWnd = CreateWindow(WIN32CLASS_WATERFALL, NULL, dwStyle,
		x, y, nWidth, nHeight, hWndParent, NULL, hInstance, (void*)wf);
	if (! wf->hWnd)
		return FALSE;
	SetWindowLong(wf->hWnd, GWL_USERDATA, (long)wf);
	{
		LOGFONT logfont;
		memset(&logfont, 0, sizeof(LOGFONT));
		logfont.lfHeight  = -9;
		logfont.lfWeight  = FW_NORMAL;
		logfont.lfCharSet = ANSI_CHARSET;
		_tcscpy(logfont.lfFaceName, _T("Tahoma"));
		wf->hFont = CreateFontIndirect(&logfont);
	}

//	calculate_frequencies(wf);
	return AllocPixbuf(wf, FALSE) && PrepareRulerBitmap(wf);
}

void waterfall_destroy(Waterfall *wf)
{
	DeleteObject(wf->hBitmap);
#ifdef WATERFALL_RULER_BUFFERED
	DeleteObject(wf->hBitmapRuler);
#endif /* WATERFALL_RULER_BUFFERED */
	DeleteObject(wf->hFont);
	DestroyWindow(wf->hWnd);
	wf->hWnd		= NULL;

	free(wf->aColorTable);
	wf->aColorTable		= 0;
	wf->nColorTableLen	= 0;

	free(wf->pixbuf);
	wf->pixbuf		= NULL;
	wf->pixbufptr	= 0;
	wf->pixbufsize	= 0;

	free(wf->inbuf);
	free(wf->specbuf);
	free(wf->peakbuf);
	wf->inbuf		= NULL;
	wf->specbuf		= NULL;
	wf->peakbuf		= NULL;

//	kiss_fftr_free(wf->kiss_fftr_state);
//	wf->kiss_fftr_state = NULL;
}

void waterfall_load(Waterfall *wf)
{
	HKEY  hKeyStnInfo = 0;
	DWORD dwType	  = REG_DWORD;
	DWORD dwSize      = 4;

	waterfall_load_defaults(wf);
	if (RegOpenKeyEx(HKEY_CURRENT_USER, _T("Software\\OK1IAK\\PocketDigi\\Waterfall"), 0,
		KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE | KEY_READ, &hKeyStnInfo) != ERROR_SUCCESS)
		return;

	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKeyStnInfo, _T("Magnification"), 0, &dwType, 
		(LPBYTE)&wf->config.magnification, &dwSize);

	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKeyStnInfo, _T("Speed"), 0, &dwType, 
		(LPBYTE)&wf->config.speed, &dwSize);

	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKeyStnInfo, _T("Threshold"), 0, &dwType, 
		(LPBYTE)&wf->config.iDecibelsThreshold, &dwSize);

	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKeyStnInfo, _T("Range"), 0, &dwType, 
		(LPBYTE)&wf->config.iDecibelsRange, &dwSize);

	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKeyStnInfo, _T("AVC"), 0, &dwType, 
		(LPBYTE)&wf->config.bAVC, &dwSize);

	dwType = REG_DWORD; dwSize = 4;
	RegQueryValueEx(hKeyStnInfo, _T("Direction"), 0, &dwType, 
		(LPBYTE)&wf->config.m_nDirection, &dwSize);

	RegCloseKey(hKeyStnInfo);
}

void waterfall_load_defaults(Waterfall *wf)
{
	wf->config.magnification		= WATERFALL_MAG_1;
	wf->config.mode					= WATERFALL_MODE_NORMAL;
	wf->config.speed				= WATERFALL_SPEED_NORMAL;
	wf->config.m_nDirection			= WATERFALL_DIR_VERT_UP;
	wf->config.iDecibelsThreshold	= 10;
	wf->config.iDecibelsRange		= 75;
	wf->config.bAVC					= TRUE;
}

void waterfall_store(Waterfall *wf)
{
	HKEY  hKeyStnInfo   = 0;
	DWORD dwDisposition = 0;
	DWORD dwType	    = REG_SZ;
	DWORD dwSize        = 0;

	if (RegCreateKeyEx(HKEY_CURRENT_USER, _T("Software\\OK1IAK\\PocketDigi\\Waterfall"), 0, 0,
		REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, 0, &hKeyStnInfo, &dwDisposition) != ERROR_SUCCESS)
		return;

	RegSetValueEx(hKeyStnInfo, _T("Magnification"), 0, REG_DWORD,
		(LPBYTE)&wf->config.magnification, 4);
	RegSetValueEx(hKeyStnInfo, _T("Speed"), 0, REG_DWORD,
		(LPBYTE)&wf->config.speed, 4);
	RegSetValueEx(hKeyStnInfo, _T("Threshold"), 0, REG_DWORD,
		(LPBYTE)&wf->config.iDecibelsThreshold, 4);
	RegSetValueEx(hKeyStnInfo, _T("Range"), 0, REG_DWORD,
		(LPBYTE)&wf->config.iDecibelsRange, 4);
	RegSetValueEx(hKeyStnInfo, _T("AVC"), 0, REG_DWORD,
		(LPBYTE)&wf->config.bAVC, 4);
	RegSetValueEx(hKeyStnInfo, _T("Direction"), 0, REG_DWORD,
		(LPBYTE)&wf->config.m_nDirection, 4);

	RegCloseKey(hKeyStnInfo);
}

void waterfall_update_menu(Waterfall *wf, HMENU hMenu)
{
	HMENU hMenuZoom      = 0;
	HMENU hMenuSpeed     = 0;
	HMENU hMenuDirection = 0;
	int   i;
	for (i = 0; i < 30; ++ i) 
	{
		TCHAR buf[80];
		MENUITEMINFO mii;
		memset((char *)&mii, 0, sizeof(MENUITEMINFO));
		mii.cbSize = sizeof(MENUITEMINFO);
		if (! GetMenuItemInfo(hMenu, 0, TRUE, &mii))
			break;
		mii.fMask      = MIIM_TYPE;  // to get dwTypeData
		mii.fType      = MFT_STRING; // to get dwTypeData
		mii.dwTypeData = buf;
		mii.cch        = 80;
		GetMenuItemInfo(hMenu, i, TRUE, &mii);
		if (_tcscmp(buf, _T("&Zoom")) == 0)
			hMenuZoom      = GetSubMenu(hMenu, i);
		else if (_tcscmp(buf, _T("&Speed")) == 0)
			hMenuSpeed     = GetSubMenu(hMenu, i);
		else if (_tcscmp(buf, _T("&Direction")) == 0)
			hMenuDirection = GetSubMenu(hMenu, i);
	}
	CheckMenuRadioItem(hMenuZoom, ID_FFTSIZE_025, ID_FFTSIZE_2, 
		ID_FFTSIZE_025 + wf->config.magnification, MF_BYCOMMAND);
	CheckMenuRadioItem(hMenuSpeed, ID_WATERFALL_SPEED_HALF, ID_WATERFALL_SPEED_16, 
		ID_WATERFALL_SPEED_HALF + wf->config.speed, MF_BYCOMMAND);
	if (wf->config.m_nDirection & WATERFALL_DIR_VERT)
		i = (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) ? 0 : 1;
	else
		i = (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) ? 2 : 3;
	CheckMenuRadioItem(hMenuDirection, ID_WATERFALL_DIRECTION_VERT_UP, ID_WATERFALL_DIRECTION_HORZ_RIGHT, 
		ID_WATERFALL_DIRECTION_VERT_UP + i, MF_BYCOMMAND);
	CheckMenuItem(hMenu, ID_WATERFALL_AVC, MF_BYCOMMAND | (wf->config.bAVC ? MF_CHECKED : MF_UNCHECKED));
}

static int SpeedToOverlap(const Waterfall *wf)
{
	switch (wf->config.speed) {
	case WATERFALL_SPEED_HALF:		return 2048;
	case WATERFALL_SPEED_NORMAL:	return 1024;
	case WATERFALL_SPEED_DOUBLE:	return 512;
	case WATERFALL_SPEED_TRIPLE:	return 341;
	case WATERFALL_SPEED_4:			return 256;
	case WATERFALL_SPEED_8:			return 128;
	case WATERFALL_SPEED_12:		return 85;
	case WATERFALL_SPEED_16:		return 64;
	}
	return 0;
}

void waterfall_set_magnification(Waterfall *wf, wf_mag_t mag, BOOL bUpdateUI)
{
	int overlap;

	switch (mag) {
	case WATERFALL_MAG_025:
		if (wf->fftlen == WATERFALL_FFTLEN_025)
			return;
		wf->fftlen = WATERFALL_FFTLEN_025;
		break;
	case WATERFALL_MAG_05:
		if (wf->fftlen == WATERFALL_FFTLEN_05)
			return;
		wf->fftlen = WATERFALL_FFTLEN_05;
		break;
	case WATERFALL_MAG_0:
		if (wf->fftlen == WATERFALL_FFTLEN_0)
			return;
		wf->fftlen = WATERFALL_FFTLEN_0;
		break;
	case WATERFALL_MAG_1:
		if (wf->fftlen == WATERFALL_FFTLEN_1)
			return;
		wf->fftlen = WATERFALL_FFTLEN_1;
		break;
	case WATERFALL_MAG_2:
		if (wf->fftlen == WATERFALL_FFTLEN_2)
			return;
		wf->fftlen = WATERFALL_FFTLEN_2;
		break;
	case WATERFALL_MAG_4:
		if (wf->fftlen == WATERFALL_FFTLEN_4)
			return;
		wf->fftlen = WATERFALL_FFTLEN_4;
		break;
	default:
//		g_warning("Unsupported magnification: %d\n", mag);
		return;
	}

	wf->config.magnification = mag;

	overlap = SpeedToOverlap(wf);
	if (overlap > wf->fftlen) {
		wf->nAverages = (overlap + wf->fftlen - 1) / wf->fftlen;
	} else 
		wf->nAverages = 1;
	wf->iAverage = 0;

	if (! bUpdateUI)
		return;

	AllocPixbuf(wf, TRUE);
	PrepareRulerBitmap(wf);

	memset(wf->specbuf, 0, sizeof(short) * WATERFALL_FFTLEN_MAX);
	memset(wf->peakbuf, 0, sizeof(short) * WATERFALL_FFTLEN_MAX);
	memset(wf->inbuf,   0, sizeof(short) * WATERFALL_FFTLEN_MAX);
	wf->inptr = 0;

	InvalidateRect(wf->hWnd, 0, FALSE);
}

void waterfall_set_speed(Waterfall *wf, wf_speed_t speed)
{
	int overlap;
	wf->config.speed = speed;
	overlap = SpeedToOverlap(wf);
	if (overlap > wf->fftlen) {
		wf->nAverages = (overlap + wf->fftlen - 1) / wf->fftlen;
	} else 
		wf->nAverages = 1;
	wf->iAverage = 0;
	_ASSERT(SpeedToOverlap(wf) / wf->nAverages <= wf->fftlen);
}

void waterfall_set_direction(Waterfall *wf, wf_direction_t dir)
{
	wf->config.m_nDirection = dir;
	AllocPixbuf(wf, FALSE);
	PrepareRulerBitmap(wf);

	memset(wf->specbuf, 0, sizeof(short) * WATERFALL_FFTLEN_MAX);
	memset(wf->peakbuf, 0, sizeof(short) * WATERFALL_FFTLEN_MAX);
	memset(wf->inbuf,   0, sizeof(short) * WATERFALL_FFTLEN_MAX);
	wf->inptr = 0;

	InvalidateRect(wf->hWnd, 0, FALSE);
}

static void draw_ruler(Waterfall *wf, HDC hDC)
{
	RECT	rect, rect2;
	int		i, iResolution, iTickPosMajorTop, iPosTickBottom, iPosText, iSel, iMax;
	TCHAR	label[8];
	HGDIOBJ hOldPen, hOldFont, hOldBrush;
	POINT   aPoints[3];
	int     nWidth, nHeight;
	BOOL	bHasArrows = TRUE;
	Trx    *trx = s_aChannels[s_iChannelActive];
	int     iChannel;

#ifndef WATERFALL_RULER_BUFFERED
	int		iMajorInc, iMinorInc, iFreq, iMin, iMarkerPosTop, iTickPosMinorTop;
	switch (wf->fftlen) {
		case WATERFALL_FFTLEN_025:
			iMajorInc   = 2000;
			iMinorInc   = 200;
			break;
		case WATERFALL_FFTLEN_05:
			iMajorInc   = 1000;
			iMinorInc   = 200;
			break;
		case WATERFALL_FFTLEN_0:
			iMajorInc   = 500;
			iMinorInc   = 100;
			break;
		case WATERFALL_FFTLEN_1:
			iMajorInc   = 200;
			iMinorInc   = 20;
			break;
		case WATERFALL_FFTLEN_2:
			iMajorInc   = 100;
			iMinorInc   = 20;
			break;
		case WATERFALL_FFTLEN_4:
			iMajorInc   = 50;
			iMinorInc   = 10;
			break;
	}
#endif /* WATERFALL_RULER_BUFFERED */

	iResolution = GetMultFreqToPos(wf);

	GetClientRect(wf->hWnd, &rect);

#ifndef WATERFALL_RULER_BUFFERED
	iMin = ((wf->ruler_ref_x << 16) - (1 << 15)) / iResolution + RULER_HEIGHT;
#endif /* WATERFALL_RULER_BUFFERED */
	iMax = (((wf->ruler_ref_x + rect.right - rect.left) << 16) - (1 << 15)) / iResolution - RULER_HEIGHT;

	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) {
			int  iHeight     = rect.bottom - rect.top - RULER_HEIGHT;
			iPosTickBottom   = iHeight;
			iTickPosMajorTop = iHeight + 5;
			iPosText		 = iHeight + 5;
	#ifndef WATERFALL_RULER_BUFFERED
			iTickPosMinorTop = iHeight + 2;
			iMarkerPosTop    = iHeight + 7;
	#endif /* WATERFALL_RULER_BUFFERED */
			rect.top		 = rect.bottom - RULER_HEIGHT;
		} else {
			iPosTickBottom   = RULER_HEIGHT - 1;
			iTickPosMajorTop = RULER_HEIGHT - 6;
			iPosText		 = -2;
	#ifndef WATERFALL_RULER_BUFFERED
			iTickPosMinorTop = RULER_HEIGHT - 3;
			iMarkerPosTop    = RULER_HEIGHT - 8;
	#endif /* WATERFALL_RULER_BUFFERED */
			rect.bottom      = rect.top + RULER_HEIGHT;
		}
	} else {
		if (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) {
			int iWidth       = rect.right - rect.left - RULER_WIDTH;
			iPosTickBottom   = iWidth;
			iTickPosMajorTop = iWidth + 5;
			iPosText		 = iWidth + 7;
	#ifndef WATERFALL_RULER_BUFFERED
			iTickPosMinorTop = iWidth + 2;
			iMarkerPosTop    = iWidth + 7;
	#endif /* WATERFALL_RULER_BUFFERED */
			rect.left		 = rect.right - RULER_WIDTH;
		} else {
			iPosTickBottom   = RULER_WIDTH - 1;
			iTickPosMajorTop = RULER_WIDTH - 6;
			iPosText		 = 0;
	#ifndef WATERFALL_RULER_BUFFERED
			iTickPosMinorTop = RULER_WIDTH - 3;
			iMarkerPosTop    = RULER_WIDTH - 8;
	#endif /* WATERFALL_RULER_BUFFERED */
			rect.right       = rect.left + RULER_WIDTH;
		}
	}

	hOldPen  = SelectObject(hDC, GetStockObject(WHITE_PEN));
	hOldFont = SelectObject(hDC, wf->hFont);

#ifndef WATERFALL_RULER_BUFFERED
	rect2.left   = rect.left;
	rect2.right  = rect.right;
	rect2.top    = rect.top;
	rect2.bottom = rect.bottom;
	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		rect2.left   += RULER_HEIGHT;
		rect2.right  -= RULER_HEIGHT;
	} else {
		rect2.top    += RULER_HEIGHT;
		rect2.bottom -= RULER_HEIGHT;
	}
	FillRect(hDC, &rect2, GetStockObject(BLACK_BRUSH));

	SetTextColor(hDC, RGB(255, 255, 255));
	SetBkColor(hDC, RGB(0, 0, 0));
	iFreq = 0;
	
	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		aPoints[0].y = iPosTickBottom;
		aPoints[1].y = iTickPosMinorTop;
	} else {
		aPoints[0].x = iPosTickBottom;
		aPoints[1].x = iTickPosMinorTop;
	}
	while (iFreq < iMax) {
		if (iFreq >= iMin) {
			int iPos = ((iFreq * iResolution + (1 << 15)) >> 16) - wf->ruler_ref_x;
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
				aPoints[0].x = iPos;
				aPoints[1].x = iPos;
			} else {
				iPos = rect.bottom - iPos;
				aPoints[0].y = iPos;
				aPoints[1].y = iPos;
			}
			Polyline(hDC, aPoints, 2);
		}
		iFreq += iMinorInc;
	}

	iFreq = 0;
	if (wf->config.m_nDirection & WATERFALL_DIR_VERT)
		aPoints[1].y = iTickPosMajorTop;
	else
		aPoints[1].x = iTickPosMajorTop;
	while (iFreq < iMax) {
		if (iFreq >= iMin) {
			int iPos = ((iFreq * iResolution + (1 << 15)) >> 16) - wf->ruler_ref_x;
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
				aPoints[0].x = iPos;
				aPoints[1].x = iPos;
			} else {
				iPos = rect.bottom - iPos;
				aPoints[0].y = iPos;
				aPoints[1].y = iPos;
			}
			Polyline(hDC, aPoints, 2);
			_stprintf(label, _T("%d"), iFreq);
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT)
				ExtTextOut(hDC, iPos, iPosText, 0, NULL, label, _tcslen(label), NULL);
			else
				ExtTextOut(hDC, iPosText, iPos, 0, NULL, label, _tcslen(label), NULL);
		}
		iFreq += iMajorInc;
	}
#else /* WATERFALL_RULER_BUFFERED */
	{
		HDC      hBmpDC  = CreateCompatibleDC(hDC);
		HGDIOBJ  hObjOld = SelectObject(hBmpDC, wf->hBitmapRuler);
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
			rect2.left   = wf->fftlen >> 1;
			rect2.right  = rect.right;
			rect2.top    = 0;
			rect2.bottom = rect.bottom;
			if (rect2.left < rect2.right) {
				BitBlt(hDC, rect.left, rect.top, rect.right - rect.left, RULER_HEIGHT, 
					hBmpDC, wf->ruler_ref_x, 0, SRCCOPY);
				rect2.left += 32;
				FillRect(hDC, &rect2, GetStockObject(BLACK_BRUSH));
				bHasArrows = FALSE;
			} else
				BitBlt(hDC, rect.left + RULER_HEIGHT, rect.top, rect.right - rect.left - (RULER_HEIGHT << 1), RULER_HEIGHT, 
					hBmpDC, wf->ruler_ref_x + RULER_HEIGHT, 0, SRCCOPY);
		} else {
			rect2.left   = 0;
			rect2.right  = rect.right;
			rect2.top    = wf->fftlen >> 1;
			rect2.bottom = rect.bottom;
			if (rect2.top < rect2.bottom) {
				BitBlt(hDC, rect.left, rect.top, RULER_WIDTH, rect.bottom - rect.top, 
					hBmpDC, 0, (wf->fftlen >> 1) - wf->ruler_ref_x - rect.bottom, SRCCOPY);
				rect2.top += 32;
				FillRect(hDC, &rect2, GetStockObject(BLACK_BRUSH));
				bHasArrows = FALSE;
			} else
				BitBlt(hDC, rect.left, rect.top + RULER_HEIGHT, RULER_WIDTH, rect.bottom - rect.top - (RULER_HEIGHT << 1), 
					hBmpDC, 0, (wf->fftlen >> 1) - wf->ruler_ref_x - rect.bottom + RULER_HEIGHT, SRCCOPY);
		}
		SelectObject(hBmpDC, hObjOld);
		DeleteDC(hBmpDC);
	}
#endif /* WATERFALL_RULER_BUFFERED */

	SetTextColor(hDC, RGB(0, 0, 0));
	SetBkColor(hDC, RGB(255, 255, 255));
	for (iChannel = 0; iChannel < CHANNELS_MAX; ++ iChannel) {
		Trx *pThis = s_aChannels[iChannel];
		if (iChannel != s_iChannelActive && pThis != 0) {
			RECT rect2;
			SIZE sz;
			int  iPos = ((pThis->nRxFrequency * (iResolution >> FREQ_FRAC_BITS) + (1 << 15)) >> 16) - wf->ruler_ref_x;
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
				rect2.left   = iPos - LABEL_WIDTH + 1;
				rect2.right  = iPos + LABEL_WIDTH;
				if (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) {
					rect2.top    = iTickPosMajorTop;
					rect2.bottom = iPosTickBottom + RULER_HEIGHT;
				} else {
					rect2.top    = 0;
					rect2.bottom = iTickPosMajorTop;
				}
				FillRect(hDC, &rect2, GetStockObject(WHITE_BRUSH));
				aPoints[0].x = iPos;
				aPoints[1].x = iPos;
			} else {
				iPos = rect.bottom - iPos;
				rect2.top    = iPos - LABEL_HEIGHT + 1;
				rect2.bottom = iPos + LABEL_HEIGHT;
				if (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) {
					rect2.left  = iTickPosMajorTop;
					rect2.right = iPosTickBottom + RULER_HEIGHT;
				} else {
					rect2.left  = iTickPosMajorTop - RULER_HEIGHT;
					rect2.right = iTickPosMajorTop;
				}
				FillRect(hDC, &rect2, GetStockObject(WHITE_BRUSH));
				aPoints[0].y = iPos;
				aPoints[1].y = iPos;
			}
			Polyline(hDC, aPoints, 2);
			_stprintf(label, _T("%d"), iChannel);
			GetTextExtentPoint(hDC, label, 1, &sz);
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT)
				ExtTextOut(hDC, iPos - (sz.cx >> 1) + 1, iPosText, 0, NULL, label, 1, NULL);
			else
				ExtTextOut(hDC, rect2.left + 2, rect2.top + 2, 0, NULL, label, 1, NULL);
		}
	}

	SetTextColor(hDC, RGB(255, 255, 255));
	SetBkColor(hDC, RGB(0, 0, 0));
	if (trx->bandwidth != 0) {
		int     iSelLow  = ((trx->nRxFrequency - (trx->bandwidth >> 1)) * (iResolution >> FREQ_FRAC_BITS) + (1 << 15)) >> 16;
		int     iSelHigh = ((trx->nRxFrequency + (trx->bandwidth >> 1)) * (iResolution >> FREQ_FRAC_BITS) + (1 << 15)) >> 16;
		if (iSelLow + 12 < iSelHigh) {
			// Draw bandwidth indicator only if the span is bigger than the arrow
			HPEN    hPen     = CreatePen(PS_SOLID, 0, RGB(255, 0, 0));
			HGDIOBJ hPenOld  = SelectObject(hDC, hPen);
			iSelLow  -= wf->ruler_ref_x;
			iSelHigh -= wf->ruler_ref_x;
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
				aPoints[0].x   = iSelLow;
				aPoints[1].x   = iSelLow;
				if (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) {
					aPoints[0].y   = iPosTickBottom;
					aPoints[1].y   = iPosTickBottom + RULER_HEIGHT;
				} else {
					aPoints[0].y   = 0;
					aPoints[1].y   = RULER_HEIGHT;
				}
				Polyline(hDC, aPoints, 2);
				aPoints[0].x   = iSelHigh;
				aPoints[1].x   = iSelHigh;
				Polyline(hDC, aPoints, 2);
				aPoints[0].x   = iSelLow;
				aPoints[0].y   = iTickPosMajorTop;
				aPoints[1].x   = iSelHigh;
				aPoints[1].y   = iTickPosMajorTop;
				Polyline(hDC, aPoints, 2);
			} else {
				iSelLow  = rect.bottom - iSelLow;
				iSelHigh = rect.bottom - iSelHigh;
				aPoints[0].y   = iSelLow;
				aPoints[1].y   = iSelLow;
				if (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) {
					aPoints[0].x   = iPosTickBottom;
					aPoints[1].x   = iPosTickBottom + RULER_WIDTH;
				} else {
					aPoints[0].x   = 0;
					aPoints[1].x   = RULER_WIDTH;
				}
				Polyline(hDC, aPoints, 2);
				aPoints[0].y   = iSelHigh;
				aPoints[1].y   = iSelHigh;
				Polyline(hDC, aPoints, 2);
				aPoints[0].x   = iTickPosMajorTop;
				aPoints[0].y   = iSelLow;
				aPoints[1].x   = iTickPosMajorTop;
				aPoints[1].y   = iSelHigh;
				Polyline(hDC, aPoints, 2);
			}
			SelectObject(hDC, hPenOld);
			DeleteObject(hPen);
		}
	}

	// frequency indicator of the actual channel, TX frequency
	if (trx->bTxLock) {
		HPEN    hPen       = CreatePen(PS_SOLID, 0, RGB(255, 0, 0));
		HGDIOBJ hPenOld    = SelectObject(hDC, hPen);
		HBRUSH  hBrush     = CreateSolidBrush(RGB(255, 0, 0));
		HGDIOBJ hBrushOld  = SelectObject(hDC, hBrush);
		iSel = ((trx->nTxFrequency * (iResolution >> FREQ_FRAC_BITS) + (1 << 15)) >> 16) - wf->ruler_ref_x;
		if (iSel >= 0 && iSel < iMax) {
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
				aPoints[0].x = iSel;
				aPoints[1].x = iSel - 5;
				aPoints[2].x = iSel + 5;
				aPoints[0].y = iPosTickBottom;
				aPoints[1].y = iTickPosMajorTop;
				aPoints[2].y = iTickPosMajorTop;
			} else {
				iSel = rect.bottom - iSel;
				aPoints[0].x = iPosTickBottom;
				aPoints[1].x = iTickPosMajorTop;
				aPoints[2].x = iTickPosMajorTop;
				aPoints[0].y = iSel;
				aPoints[1].y = iSel - 5;
				aPoints[2].y = iSel + 5;
			}
			Polygon(hDC, aPoints, 3);
		}
		SelectObject(hDC, hBrushOld);
		DeleteObject(hBrush);
		SelectObject(hDC, hPenOld);
		DeleteObject(hPen);
	}

	// frequency indicator of the actual channel
	iSel = ((trx->nRxFrequency * (iResolution >> FREQ_FRAC_BITS) + (1 << 15)) >> 16) - wf->ruler_ref_x;
	if (iSel >= 0 && iSel < iMax) {
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
			aPoints[0].x = iSel;
			aPoints[1].x = iSel - 5;
			aPoints[2].x = iSel + 5;
			aPoints[0].y = iPosTickBottom;
			aPoints[1].y = iTickPosMajorTop;
			aPoints[2].y = iTickPosMajorTop;
		} else {
			iSel = rect.bottom - iSel;
			aPoints[0].x = iPosTickBottom;
			aPoints[1].x = iTickPosMajorTop;
			aPoints[2].x = iTickPosMajorTop;
			aPoints[0].y = iSel;
			aPoints[1].y = iSel - 5;
			aPoints[2].y = iSel + 5;
		}
		Polygon(hDC, aPoints, 3);
	}

	if (bHasArrows) {
		// Left, right rectangle - background for the left/right arrows
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) {
				rect.top    = iPosTickBottom;
				rect.bottom = iPosTickBottom + RULER_HEIGHT;
			} else {
				rect.top    = 0;
				rect.bottom = RULER_HEIGHT;
			}
			nWidth      = rect.right - rect.left;
			rect.left   = 0;
			rect.right  = RULER_HEIGHT;
			FillRect(hDC, &rect, GetStockObject(WHITE_BRUSH));
			rect.left   = nWidth - RULER_HEIGHT;
			rect.right  = nWidth;
			FillRect(hDC, &rect, GetStockObject(WHITE_BRUSH));
		} else {
			nHeight = rect.bottom - rect.top;
			if (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) {
				rect.left  = iPosTickBottom;
				rect.right = iPosTickBottom + RULER_WIDTH;
			} else {
				rect.left  = 0;
				rect.right = RULER_WIDTH;
			}
			rect.top    = 0;
			rect.bottom = RULER_HEIGHT;
			FillRect(hDC, &rect, GetStockObject(WHITE_BRUSH));
			rect.top    = nHeight - RULER_HEIGHT;
			rect.bottom = nHeight;
			FillRect(hDC, &rect, GetStockObject(WHITE_BRUSH));
		}
		
		SelectObject(hDC, GetStockObject(BLACK_PEN));
		hOldBrush = SelectObject(hDC, GetStockObject(BLACK_BRUSH));
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
			// left arrow
			aPoints[0].x = 3;
			aPoints[1].x = RULER_HEIGHT - 5;
			aPoints[2].x = RULER_HEIGHT - 5;
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) {
				aPoints[0].y = iPosTickBottom + (RULER_HEIGHT >> 1);
				aPoints[1].y = iPosTickBottom + 1;
				aPoints[2].y = iPosTickBottom + RULER_HEIGHT - 1;
			} else {
				aPoints[0].y = 0 + (RULER_HEIGHT >> 1);
				aPoints[1].y = 1;
				aPoints[2].y = RULER_HEIGHT - 1;
			}
			Polygon(hDC, aPoints, 3);

			// right arrow
			aPoints[0].x = nWidth - 4;
			aPoints[1].x = nWidth - RULER_HEIGHT + 4;
			aPoints[2].x = nWidth - RULER_HEIGHT + 4;
		} else {
			// top arrow
			aPoints[0].y = 3;
			aPoints[1].y = RULER_HEIGHT - 5;
			aPoints[2].y = RULER_HEIGHT - 5;
			if (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) {
				aPoints[0].x = iPosTickBottom + (RULER_WIDTH >> 1);
				aPoints[1].x = iPosTickBottom + 8;
				aPoints[2].x = iPosTickBottom + RULER_WIDTH - 8;
			} else {
				aPoints[0].x = (RULER_WIDTH >> 1);
				aPoints[1].x = 8;
				aPoints[2].x = RULER_WIDTH - 8;
			}
			Polygon(hDC, aPoints, 3);

			// bottom arrow
			aPoints[0].y = nHeight - 4;
			aPoints[1].y = nHeight - RULER_HEIGHT + 4;
			aPoints[2].y = nHeight - RULER_HEIGHT + 4;
		}
		Polygon(hDC, aPoints, 3);
		SelectObject(hDC, hOldPen);
		SelectObject(hDC, hOldFont);
		SelectObject(hDC, hOldBrush);
	}

	for (i = 0; i < CHANNELS_MAX; ++ i) {
		Trx *trx = s_aChannels[i];
		if (trx != 0)
			wf->aRXFreqPrev[i] = trx->nRxFrequency;
	}
}

static void draw_waterfall_line(Waterfall *wf, HDC hDC, int iRow, COLORREF *pData, int nLength)
{
	int    i;
	UCHAR *pPixels = (UCHAR*)wf->pBitmapBits;
	for (i = 0; i < nLength; ++ i) {
		COLORREF  clr  = pData[i];
		UCHAR    *pClr = (UCHAR*)(&clr) + 2;
		*pPixels++ = *pClr--;
		*pPixels++ = *pClr--;
		*pPixels++ = *pClr;
	}
	{
		HDC      hBmpDC  = CreateCompatibleDC(hDC);
		HGDIOBJ  hObjOld = SelectObject(hBmpDC, wf->hBitmap);
		BitBlt(hDC, 0, iRow, nLength, 1, hBmpDC, 0, 0, SRCCOPY);
		SelectObject(hBmpDC, hObjOld);
		DeleteDC(hBmpDC);
	}
}

static void draw_waterfall_column(Waterfall *wf, HDC hDC, int iColumn, COLORREF *pData, int nLength)
{
	int    i;
	UCHAR *pPixels = (UCHAR*)wf->pBitmapBits;
	for (i = 0; i < nLength; ++ i) {
		COLORREF  clr  = pData[i];
		UCHAR    *pClr = (UCHAR*)(&clr) + 2;
		*pPixels++ = *pClr--;
		*pPixels++ = *pClr--;
		*pPixels++ = *pClr;
		pPixels += 9; // rows are always aligned to 4. Skip the rest 3 pixels
	}
	{
		HDC      hBmpDC  = CreateCompatibleDC(hDC);
		HGDIOBJ  hObjOld = SelectObject(hBmpDC, wf->hBitmap);
		BitBlt(hDC, iColumn, 0, 1, nLength, hBmpDC, 0, 0, SRCCOPY);
		SelectObject(hBmpDC, hObjOld);
		DeleteDC(hBmpDC);
	}
}

static void draw_waterfall(Waterfall *wf, HDC hDC, BOOL bRefreshView, BOOL bRefreshRuler)
{
	RECT    rect;
	POINT   aPoints[2];
	int     nWidth, nHeight, nWidthBuf, nWidthFFT, iPos, i;
	HGDIOBJ hOldPen;

	GetClientRect(wf->hWnd, &rect);
	nWidth		= rect.right  - rect.left;
	nHeight		= rect.bottom - rect.top;
	nWidthBuf	= wf->fftlen >> 1;
	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		nHeight	   -= RULER_HEIGHT;
		nWidthFFT	= nWidth;
		iPos		= wf->pixbufptr - (bRefreshView ? nHeight : 1) * nWidthBuf;
	} else {
		nWidth	   -= RULER_WIDTH;
		nWidthFFT	= nHeight;
		iPos		= wf->pixbufptr - (bRefreshView ? nWidth : 1) * nWidthBuf;
	}

	if (iPos < 0)
		iPos += wf->pixbufsize;

	if (bRefreshRuler)
		draw_ruler(wf, hDC);

	if (! bRefreshView) {
		RECT rect;
		rect.left   = 0;
		rect.right  = nWidth;
		rect.top    = 0;
		rect.bottom = nHeight;
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) {
				ScrollWindowEx(wf->hWnd, 0, -1, &rect, 0, 0, 0, 0);
			} else {
				rect.top    += RULER_HEIGHT;
				rect.bottom += RULER_HEIGHT;
				ScrollWindowEx(wf->hWnd, 0,  1, &rect, 0, 0, 0, 0);
			}
		} else {
			if (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) {
				ScrollWindowEx(wf->hWnd, -1, 0, &rect, 0, 0, 0, 0);
			} else {
				rect.left  += RULER_WIDTH;
				rect.right += RULER_WIDTH;
				ScrollWindowEx(wf->hWnd, 1, 0, &rect, 0, 0, 0, 0);
			}
		}
	}

	if (nWidthFFT > nWidthBuf)
		nWidthFFT = nWidthBuf;

	hOldPen = SelectObject(hDC, GetStockObject(BLACK_PEN));

	//FIXME add region detection for update
/*
	if (GetUpdateRect(wf->hWnd, &rectUpdate, FALSE)) {
	} else {
	}
*/

	if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
		for (i = (bRefreshView ? 0 : (nHeight - 1)); i < nHeight; ++ i) {
			int iRow = (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) ? i : (nHeight + RULER_HEIGHT - i - 1);
			draw_waterfall_line(wf, hDC, iRow,
				wf->pixbuf + wf->ruler_ref_x + iPos, nWidthFFT);
			if (nWidthFFT < nWidth) {
				aPoints[0].x = nWidthFFT;
				aPoints[0].y = iRow;
				aPoints[1].x = nWidth;
				aPoints[1].y = iRow;
				Polyline(hDC, aPoints, 2);
			}
			iPos += nWidthBuf;
			if (iPos == wf->pixbufsize)
				iPos = 0;
		}
	} else {
		for (i = (bRefreshView ? 0 : (nWidth - 1)); i < nWidth; ++ i) {
			int iColumn = (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) ? i : (nWidth + RULER_WIDTH - i - 1);
			draw_waterfall_column(wf, hDC, iColumn,
				wf->pixbuf + wf->ruler_ref_x + iPos, nWidthFFT);
			if (nWidthFFT < nHeight) {
				aPoints[0].x = iColumn;
				aPoints[0].y = nWidthFFT;
				aPoints[1].x = iColumn;
				aPoints[1].y = nHeight;
				Polyline(hDC, aPoints, 2);
			}
			iPos += nWidthBuf;
			if (iPos == wf->pixbufsize)
				iPos = 0;
		}
	}

	SelectObject(hDC, hOldPen);
}

static void draw_spectrum(Waterfall *wf, HDC hDC, BOOL bRefresh, BOOL peak)
{
/*
	GtkWidget *widget;
	GdkSegment seg[6];
	GdkPoint *pnt;
	gint i, h;
	struct tic *tics, *list;

	widget = GTK_WIDGET(wf);

	// clear window 
	gdk_draw_rectangle(wf->pixmap, widget->style->black_gc, TRUE,
			   0,
			   0,
			   widget->allocation.width,
			   widget->allocation.height);

	// draw grid
	h = widget->allocation.height - RULER_HEIGHT - 1;
	for (i = 0; i < 6; i++) {
		seg[i].x1 = 0;
		seg[i].x2 = widget->allocation.width - 1;
		seg[i].y1 = RULER_HEIGHT + i * h / 5;
		seg[i].y2 = RULER_HEIGHT + i * h / 5;
	}
	gdk_draw_segments(wf->pixmap, wf->grid_gc, seg, 6);

	// draw ruler
	list = build_tics(wf);
	tics = list;

	while (tics) {
		if (tics->major) {
			gdk_draw_line(wf->pixmap, wf->grid_gc,
				      tics->x, RULER_HEIGHT - 9,
				      tics->x, widget->allocation.height - 1);

			gdk_draw_string(wf->pixmap,
					gtk_style_get_font(widget->style),
					wf->grid_gc,
					tics->strx,
					tics->strh + 2,
					tics->str);
		} else {
			gdk_draw_line(wf->pixmap, wf->grid_gc,
				      tics->x, RULER_HEIGHT - 5,
				      tics->x, RULER_HEIGHT - 1);
		}
		tics = tics->next;
	}

	free_tics(list);

	// draw trace
	pnt = g_new(GdkPoint, widget->allocation.width);

	h = 1 + RULER_HEIGHT - widget->allocation.height;
	for (i = 0; i < widget->allocation.width; i++) {
		gint f = i + (gint) (wf->startfreq / wf->resolution);

		if (peak)
			wf->peakbuf[i] = MAX(wf->peakbuf[f], wf->specbuf[f]);
		else
			wf->peakbuf[i] = wf->specbuf[f];

		pnt[i].x = i;
		pnt[i].y = RULER_HEIGHT + h * wf->peakbuf[i];
	}
	gdk_draw_lines(wf->pixmap, wf->trace_gc, pnt, widget->allocation.width);

	// draw markers
	draw_markers(wf);

	// draw to screen
	gdk_draw_pixmap(widget->window,
			widget->style->base_gc[widget->state],
			wf->pixmap, 
			0, 0, 0, 0,
			widget->allocation.width,
			widget->allocation.height);

	g_free(pnt);
*/
}

static void draw_scope(Waterfall *wf, HDC hDC, BOOL bRefresh)
{
/*
	GtkWidget *widget;
	GdkPoint *pnt;
	GdkSegment *seg, *segp;
	gint w, h, i, nseg;

	widget = GTK_WIDGET(wf);

	w = widget->allocation.width;
	h = widget->allocation.height;

	pnt = g_new(GdkPoint, w);
	seg = g_new(GdkSegment, w / 8 + 2);

	// calculate grid
	for (segp = seg, nseg = 0, i = 0; i < w; i += w / 8, segp++, nseg++) {
		segp->x1 = i;
		segp->x2 = i;
		segp->y1 = h / 2 - 5;
		segp->y2 = h / 2 + 5;
	}
	segp->x1 = 0;
	segp->x2 = w - 1;
	segp->y1 = h / 2;
	segp->y2 = h / 2;
	segp++;
	nseg++;
	segp->x1 = w / 2;
	segp->x2 = w / 2;
	segp->y1 = 0;
	segp->y2 = h - 1;
	segp++;
	nseg++;

	// copy trace
	for (i = 0; i < w; i++) {
		pnt[i].x = i;
		pnt[i].y = wf->inbuf[i] * h / 2 + h / 2;
	}

	// clear window
	gdk_draw_rectangle(wf->pixmap,
			   widget->style->black_gc,
			   TRUE, 0, 0, 
			   widget->allocation.width, 
			   widget->allocation.height);

	// draw grid
	gdk_draw_segments(wf->pixmap, wf->grid_gc, seg, nseg);

	// draw trace
	gdk_draw_lines(wf->pixmap, wf->trace_gc, pnt, w);

	// draw to screen
	gdk_draw_pixmap(widget->window,
			widget->style->base_gc[widget->state],
			wf->pixmap, 
			0, 0, 0, 0,
			widget->allocation.width,
			widget->allocation.height);

	g_free(pnt);
	g_free(seg);
*/
}

static void draw(Waterfall *wf, HDC hDC, BOOL bRefreshView, BOOL bRefreshRuler)
{
	switch (wf->config.mode) {
	case WATERFALL_MODE_NORMAL:
		draw_waterfall(wf, hDC, bRefreshView, bRefreshRuler);
		break;
	case WATERFALL_MODE_SPECTRUM:
		draw_spectrum(wf, hDC, bRefreshView, FALSE);
		break;
	case WATERFALL_MODE_SPECTRUM_PEAK:
		draw_spectrum(wf, hDC, bRefreshView, TRUE);
		break;
	case WATERFALL_MODE_SCOPE:
		draw_scope(wf, hDC, bRefreshView);
		break;
	default:
//		g_warning("Unknown waterfall mode: %d\n", wf->config.mode);
		break;
	}
}

static BOOL waterfall_set_data2(Waterfall *wf)
{
	int       nFFTLen  = wf->fftlen;
	int       nWidth   = nFFTLen >> 1;
	int       nFFTBits = 0;
	int       i;
	short    *aReal = (short*)malloc(2 * nFFTLen * sizeof(short) + nFFTLen * sizeof(COLORREF));
	short    *aImag = aReal + nFFTLen;
	COLORREF *aLoud = (COLORREF*)(aReal + (nFFTLen << 1));
	BOOL	  bOverloaded = FALSE;
	int		  iMaxAmp, iDecibelsThreshold, iDecibelsRange;
	int		  iReal, iImag;

	for (i = 0; i < nFFTLen; ++ i) {
		aReal[i] = wf->inbuf[i];
		aImag[i] = 0;
		if (aReal[i] < -32766 || aReal[i] > 32766)
			bOverloaded = TRUE;
	}

	window_hamming(aReal, nFFTLen);
	sorensen_realfft_radix2(aReal, nFFTLen);

	*wf->loudbuf = (*aReal) * (*aReal);
	for (i = 1; i < nWidth; ++ i) {
		iReal = aReal[i];
		iImag = aReal[nFFTLen - i];
		wf->loudbuf[i] += iReal * iReal + iImag * iImag;
	}

	if (++ wf->iAverage < wf->nAverages) {
		free(aReal);
		return FALSE;
	}

	wf->iAverage = 0;
	for (i = 0; i < nWidth; ++ i)
		wf->loudbuf[i] = db_from_ampl2_2(wf->loudbuf[i]);

#ifdef WATERFALL_EXPERIMENTAL
	{
		const int nWindowSize = 64;
		short aWindow[65];
		int j;
		for (i = 0; i < nWidth; ++ i) {
			int loudMin = 0;
			int loudMax = 0;
			int iMin = i - (nWindowSize >> 1);
			int iMax = i + (nWindowSize >> 1);
			memset(aWindow, 0, nWindowSize * sizeof(short));
			for (j = max(0, iMin); j < min(iMax, nWidth); ++ j)
				aWindow[j - iMin] = (short)(wf->loudbuf[j] >> 16);
			window_hann(aWindow, nWindowSize);
			for (j = 0; j < nWindowSize; ++ j)
				if (aWindow[j] > loudMax)
					loudMax = aWindow[j];
			for (j = max(0, iMin); j < min(iMax, nWidth); ++ j)
				aWindow[j - iMin] = 0x7fff - (short)(wf->loudbuf[j] >> 16);
			window_hann(aWindow, nWindowSize);
			for (j = 0; j < nWindowSize; ++ j)
				if (aWindow[j] > loudMin)
					loudMin = aWindow[j];
			loudMin = 0x7fff - loudMin;
			loudMin = 0;
			if (loudMax - loudMin < 30)
				loudMax = loudMin + 30;
			wf->m_pFilteredMinima[(wf->m_nFilteredLines - 1) * nWidth + i] = loudMin;
			wf->m_pFilteredMaxima[(wf->m_nFilteredLines - 1) * nWidth + i] = loudMax;
			wf->m_pOldValues     [(wf->m_nFilteredLines - 1) * nWidth + i] = (short)(wf->loudbuf[i] >> 16);
/*
			for (j = 0; j < wf->m_nFilteredLines; ++ j)
				aWindow[j] = wf->m_pFilteredMinima[j * nWidth + i];
			window_hann(aWindow, wf->m_nFilteredLines);
			loudMin = 0;
			for (j = 0; j < wf->m_nFilteredLines; ++ j)
				loudMin += aWindow[j];
			loudMin /= wf->m_nFilteredLines;
			for (j = 0; j < wf->m_nFilteredLines; ++ j)
				aWindow[j] = wf->m_pFilteredMaxima[j * nWidth + i];
			window_hann(aWindow, wf->m_nFilteredLines);
			loudMax = 0;
			for (j = 0; j < wf->m_nFilteredLines; ++ j)
				loudMax += aWindow[j];
			loudMax /= wf->m_nFilteredLines;
*/
			loudMin = 0x7fffffff;
			loudMax = 0;
			for (j = 0; j < wf->m_nFilteredLines; ++ j) {
				if (wf->m_pFilteredMinima[j * nWidth + i] < loudMin)
					loudMin = wf->m_pFilteredMinima[j * nWidth + i];
				if (wf->m_pFilteredMaxima[j * nWidth + i] > loudMax)
					loudMax = wf->m_pFilteredMaxima[j * nWidth + i];
			}
			{
				int loudSpan = max(1, loudMax - loudMin);
				int loud  = (((int)(wf->m_pOldValues[(wf->m_nFilteredLines >> 1) * nWidth + i] - loudMin)) << 8) / loudSpan;
				int color = (loud * wf->nColorTableLen + 127) >> 8;
				if (color >= wf->nColorTableLen)
					color = wf->nColorTableLen - 1;
				else if (color < 0)
					color = 0;
				aLoud[i] = wf->aColorTable[color];
			}		
		}
		for (j = 1; j < wf->m_nFilteredLines; ++ j)
			for (i = 0; i < nWidth; ++ i) {
				wf->m_pFilteredMinima[(j - 1) * nWidth + i] = wf->m_pFilteredMinima[j * nWidth + i];
				wf->m_pFilteredMaxima[(j - 1) * nWidth + i] = wf->m_pFilteredMaxima[j * nWidth + i];
				wf->m_pOldValues     [(j - 1) * nWidth + i] = wf->m_pOldValues     [j * nWidth + i];
			}
		for (i = 0; i < nWidth; ++ i)
			wf->loudbuf[i] = 0;
	}
#else
	if (wf->config.bAVC) {
		iMaxAmp = 0;
		for (i = 1; i < nWidth; ++ i)
			if (wf->loudbuf[i] > iMaxAmp)
				iMaxAmp = wf->loudbuf[i];
		iMaxAmp >>= 3;
		iMaxAmp *= 9;
		if (iMaxAmp > wf->iMaxAmp)
			wf->iMaxAmp = iMaxAmp;
		else {
			wf->iMaxAmp -= wf->iMaxAmp >> 4;
			wf->iMaxAmp += iMaxAmp >> 4;
		}
		iDecibelsThreshold  = wf->config.iDecibelsThreshold << 16;
		iDecibelsRange      = (wf->iMaxAmp - iDecibelsThreshold + (1 << 15)) >> 16;
		if (iDecibelsRange < 4)
			iDecibelsRange = 4;
	} else {
		iDecibelsThreshold  = wf->config.iDecibelsThreshold << 16;
		iDecibelsRange      = wf->config.iDecibelsRange;
	}

	for (i = 0; i < nWidth; ++ i) {
		int loud  = (wf->loudbuf[i] - iDecibelsThreshold) / iDecibelsRange;
		int color = (loud * wf->nColorTableLen + 32768) >> 16;
		if (color >= wf->nColorTableLen)
			color = wf->nColorTableLen - 1;
		else if (color < 0)
			color = 0;
		aLoud[i] = wf->aColorTable[color];
		wf->loudbuf[i] = 0;
	}
#endif

	if (bOverloaded) {
		for (i = 0; i < nWidth; i += 3)
			aLoud[i] = wf->aColorTable[wf->nColorTableLen - 1];
	}

	if (wf->pixbufptr + nWidth <= wf->pixbufsize) {
		COLORREF *ptr = wf->pixbuf + wf->pixbufptr;
		for (i = 0; i < nWidth; ++ i)
			*ptr++ = aLoud[i];
		wf->pixbufptr += nWidth;
		if (wf->pixbufptr == wf->pixbufsize)
			wf->pixbufptr = 0;
	} else {
		COLORREF *ptr  = wf->pixbuf + wf->pixbufptr;
		int	      nLen = wf->pixbufsize - wf->pixbufptr;
		for (i = 0; i < nLen; ++ i)
			*ptr++ = aLoud[i];
		ptr = 0;
		for (; i < nWidth; ++ i)
			*ptr++ = aLoud[i];
		wf->pixbufptr = nWidth - nLen;
	}

	free(aReal);
	return TRUE;
}

void waterfall_set_data(Waterfall *wf, short *data, int len)
{
	int overlap = SpeedToOverlap(wf) / wf->nAverages;
	_ASSERT(overlap <= wf->fftlen);
	while (len-- > 0) {
		wf->inbuf[wf->inptr ++] = *data++;
		if (wf->inptr >= wf->fftlen) {
			int i;
			if (wf->pixbuf != NULL && waterfall_set_data2(wf)) {
				HDC  hDC	  = GetDC(wf->hWnd);
				BOOL bRefresh = FALSE;
				if (++ wf->ruler_update_cntr > 10) {
					Trx *trx;
					for (i = 0; i < CHANNELS_MAX; ++ i) {
						trx = s_aChannels[i];
						if (trx != 0 && trx->nRxFrequency != wf->aRXFreqPrev[i])
							bRefresh = TRUE;
					}
					wf->ruler_update_cntr = 0;
				}
				draw(wf, hDC, FALSE, bRefresh);
				ReleaseDC(wf->hWnd, hDC);
			}
			for (i = 0; i < wf->inptr - overlap; ++ i)
				wf->inbuf[i] = wf->inbuf[i + overlap];
			wf->inptr -= overlap;
		}
	}
}

enum {
	WATERFALL_MOUSE_MODE_SPECTRUM = 0,
	WATERFALL_MOUSE_MODE_RULER,
	WATERFALL_MOUSE_MODE_BUTTONS,
};

LRESULT CALLBACK waterfall_wndproc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	Waterfall *wf  = (Waterfall*)GetWindowLong(hWnd, GWL_USERDATA);
	Trx		  *trx = (s_iChannelActive == -1) ? 0 : s_aChannels[s_iChannelActive];
	if (message == WM_PAINT) {
		PAINTSTRUCT paint;
		draw(wf, BeginPaint(hWnd, &paint), TRUE, TRUE);
		EndPaint(hWnd, &paint);
	} else if (message == WM_ERASEBKGND) {
		// ignore background erasing
		return TRUE;
	} else if (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN) {
		RECT rect;
		GetClientRect(wf->hWnd, &rect);
		wf->MousePrevPos.x = LOWORD(lParam);
		wf->MousePrevPos.y = HIWORD(lParam);
		wf->nMouseMode     = WATERFALL_MOUSE_MODE_SPECTRUM;
		if (message == WM_LBUTTONDOWN) {
			wf->bMouseButtonDown = TRUE;
			SetCapture(hWnd);
		}
		if (wf->config.m_nDirection & WATERFALL_DIR_VERT) {
			if (wf->config.m_nDirection & WATERFALL_DIR_VERT_UP) {
				if (wf->MousePrevPos.y >= rect.bottom - rect.top - RULER_HEIGHT)
					wf->nMouseMode = WATERFALL_MOUSE_MODE_RULER;
			} else if (wf->MousePrevPos.y <= RULER_HEIGHT)
				wf->nMouseMode = WATERFALL_MOUSE_MODE_RULER;
		} else {
			if (wf->config.m_nDirection & WATERFALL_DIR_HORZ_LEFT) {
				if (wf->MousePrevPos.x >= rect.right - rect.left - RULER_WIDTH)
					wf->nMouseMode = WATERFALL_MOUSE_MODE_RULER;
			} else if (wf->MousePrevPos.x <= RULER_WIDTH)
				wf->nMouseMode = WATERFALL_MOUSE_MODE_RULER;
		}
		if (wf->nMouseMode == WATERFALL_MOUSE_MODE_SPECTRUM && message == WM_LBUTTONDOWN) {
			int iPos  = (wf->config.m_nDirection & WATERFALL_DIR_VERT) ? wf->MousePrevPos.x : (rect.bottom - wf->MousePrevPos.y);
			int iFreq = ((wf->ruler_ref_x + iPos) * GetMultPosToFreq(wf) + (1 << (15 - FREQ_FRAC_BITS))) >> (16 - FREQ_FRAC_BITS);
			trx->nRxFrequency = iFreq;
			if (! trx->bTxLock)
				trx->nTxFrequency = iFreq;
			waterfall_draw_ruler(wf, 0);
		} else if (wf->nMouseMode == WATERFALL_MOUSE_MODE_RULER) {
			if (message == WM_LBUTTONDOWN &&
				((wf->config.m_nDirection & WATERFALL_DIR_VERT) ? 
				 (wf->MousePrevPos.x <= RULER_HEIGHT || wf->MousePrevPos.x >= rect.right  - rect.left - RULER_HEIGHT) :
			     (wf->MousePrevPos.y <= RULER_HEIGHT || wf->MousePrevPos.y >= rect.bottom - rect.top  - RULER_HEIGHT))) {
				int nWidth    = (wf->config.m_nDirection & WATERFALL_DIR_VERT) ? (rect.right - rect.left) : (rect.bottom - rect.top);
				int nRulerMax = (wf->fftlen >> 1) - nWidth;
				if ((wf->config.m_nDirection & WATERFALL_DIR_VERT) ? 
					(wf->MousePrevPos.x <= RULER_HEIGHT) : (wf->MousePrevPos.y > RULER_HEIGHT))
					wf->ruler_ref_x -= nWidth / 3;
				else
					wf->ruler_ref_x += nWidth / 3;
				if (wf->ruler_ref_x > nRulerMax)
					wf->ruler_ref_x = nRulerMax;
				if (wf->ruler_ref_x < 0)
					wf->ruler_ref_x = 0;
				{
					HDC hDC = GetDC(wf->hWnd);
					draw(wf, hDC, TRUE, TRUE);
					ReleaseDC(wf->hWnd, hDC);
				}
				wf->nMouseMode = WATERFALL_MOUSE_MODE_BUTTONS;
			} else {
				int iResolution = GetMultFreqToPos(wf);
				int iChannel;
				for (iChannel = 0; iChannel < CHANNELS_MAX; ++ iChannel) {
					Trx *pThis = s_aChannels[iChannel];
					if (iChannel != s_iChannelActive && pThis != 0) {
						int  iPos = ((pThis->nRxFrequency * (iResolution >> FREQ_FRAC_BITS) + (1 << 15)) >> 16) - wf->ruler_ref_x;
						if ((wf->config.m_nDirection & WATERFALL_DIR_VERT) ? 
							(wf->MousePrevPos.x >= iPos - LABEL_WIDTH  && wf->MousePrevPos.x <= iPos + LABEL_WIDTH) :
							(rect.bottom - wf->MousePrevPos.y >= iPos - LABEL_HEIGHT && rect.bottom - wf->MousePrevPos.y <= iPos + LABEL_HEIGHT)) {
#ifdef _WIN32_WCE
#ifdef WIN32_PLATFORM_PSPC
							SHRGINFO shrg;
							shrg.cbSize		= sizeof(SHRGINFO);
							shrg.dwFlags	= SHRG_RETURNCMD;
							shrg.hwndClient = hWnd;
							shrg.ptDown.x	= LOWORD(lParam);
							shrg.ptDown.y	= HIWORD(lParam);
							if (wmsstv_sh_recognize_gesture(&shrg) == GN_CONTEXTMENU) {
								trx_show_channel_context_menu(hWnd, shrg.ptDown.x, shrg.ptDown.y, iChannel);
							} else
#endif /* WIN32_PLATFORM_PSPC */
#endif /* _WIN32_WCE */
							if (message == WM_RBUTTONDOWN) {
								trx_show_channel_context_menu(hWnd, LOWORD(lParam), HIWORD(lParam), iChannel);
							} else {
								PostMessage(GetParent(hWnd), WM_COMMAND, ID_CHANNEL0 + iChannel, 0);
								wf->bMouseButtonDown = FALSE;
							}
							break;
						}
					}
				}
			}
		}
		SetFocus(trx->hWndSend);
	} else if (message == WM_SIZE) {
		if (wf != 0) {
			AllocPixbuf(wf, FALSE);
			InvalidateRect(wf->hWnd, 0, FALSE);
		}
	} else if (message == WM_MOUSEMOVE) {
        POINT pt;
		RECT rect;
		pt.x = LOWORD(lParam);
		pt.y = HIWORD(lParam);
		GetClientRect(wf->hWnd, &rect);
		if (wf->bMouseButtonDown) {
			if (wf->nMouseMode == WATERFALL_MOUSE_MODE_RULER) {
				int   nRulerMax;
				wf->ruler_ref_x += (wf->config.m_nDirection & WATERFALL_DIR_VERT) ? 
					(wf->MousePrevPos.x - pt.x) : (pt.y - wf->MousePrevPos.y);
				nRulerMax = (wf->fftlen >> 1) - ((wf->config.m_nDirection & WATERFALL_DIR_VERT) ? rect.right : rect.bottom);
				if (wf->ruler_ref_x > nRulerMax)
					wf->ruler_ref_x = nRulerMax;
				if (wf->ruler_ref_x < 0)
					wf->ruler_ref_x = 0;
				{
					HDC hDC = GetDC(wf->hWnd);
					draw(wf, hDC, TRUE, TRUE);
					ReleaseDC(wf->hWnd, hDC);
				}
			} else if (wf->nMouseMode == WATERFALL_MOUSE_MODE_SPECTRUM) {
				int iPos  = (wf->config.m_nDirection & WATERFALL_DIR_VERT) ? wf->MousePrevPos.x : (rect.bottom - wf->MousePrevPos.y);
				int iFreq = ((wf->ruler_ref_x + iPos) * GetMultPosToFreq(wf) + (1 << (15 - FREQ_FRAC_BITS))) >> (16 - FREQ_FRAC_BITS);
				trx->nRxFrequency = iFreq;
				if (! trx->bTxLock)
					trx->nTxFrequency = iFreq;
				waterfall_draw_ruler(wf, 0);
			}
		}
		wf->MousePrevPos.x = pt.x;
		wf->MousePrevPos.y = pt.y;
	} else if (message == WM_LBUTTONUP) {
		wf->bMouseButtonDown = FALSE;
		wf->nMouseMode       = WATERFALL_MOUSE_MODE_SPECTRUM;
		ReleaseCapture();
	} else if (message == WM_ACTIVATE)
		SetFocus(trx->hWndSend);

	return DefWindowProc(hWnd, message, wParam, lParam);
}

void waterfall_draw_ruler(Waterfall *wf, HDC hDC)
{
	if (hDC == 0) {
		HDC hDC = GetDC(wf->hWnd);
		draw_ruler(wf, hDC);
		ReleaseDC(wf->hWnd, hDC);
	} else {
		draw_ruler(wf, hDC);
	}
}
