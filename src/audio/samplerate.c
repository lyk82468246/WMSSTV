#include <windows.h>
#include <tchar.h>

#include <string.h>
#include <stdio.h>
#include <ctype.h>

#ifdef WIN32_PLATFORM_PSPC
#include "platform/wm_shell_compat.h"
#endif /* WIN32_PLATFORM_PSPC */

// #define RESAMPLE_USE_LARGE_FILTER TRUE
#define RESAMPLE_USE_LARGE_FILTER FALSE

#include "samplerate.h"
#include "sndmodem.h"
#include "dlggen.h"
#include "resource.h"
#include "misc/winsupport.h"

extern HINSTANCE	g_hInst;
extern HWND			s_hWndMain;
extern SndModem		s_SndModem;

static void UpdateResamplers(SampleRateCfg *sr)
{
	resample_free(sr->pResampleRX);
	resample_free(sr->pResampleRsId);
	resample_free(sr->pResampleTX);
	sr->pResampleRX = 0;
	sr->pResampleRsId = 0;
	sr->pResampleTX = 0;
	if (sr->nSampleRate == 8000) {
		if (sr->nPPM8000RX != 0)
			sr->pResampleRX = resample_new(sr->nBufSize, (double)(1000000 - sr->nPPM8000RX) / 1000000.0, TRUE, RESAMPLE_USE_LARGE_FILTER);
		sr->pResampleRsId = resample_new(sr->nBufSize, (11025.0 / 8000.0) * (double)(1000000 - sr->nPPM8000RX) / 1000000.0, TRUE, RESAMPLE_USE_LARGE_FILTER);
		if (sr->nPPM8000TX != 0)
			sr->pResampleTX = resample_new(sr->nBufSize, (double)(1000000 + sr->nPPM8000TX) / 1000000.0, TRUE, RESAMPLE_USE_LARGE_FILTER);
	} else if (sr->nSampleRate == 11025) {
		sr->pResampleRX = resample_new(sr->nBufSize, (8000.0 / 11025.0) * (double)(1000000 - sr->nPPM11025RX) / 1000000.0, TRUE, RESAMPLE_USE_LARGE_FILTER);
		if (sr->nPPM11025RX != 0)
			sr->pResampleRsId = resample_new(sr->nBufSize, (double)(1000000 - sr->nPPM11025RX) / 1000000.0, TRUE, RESAMPLE_USE_LARGE_FILTER);
		sr->pResampleTX = resample_new(sr->nBufSize, (11025.0 / 8000.0) * (double)(1000000 + sr->nPPM11025TX) / 1000000.0, TRUE, RESAMPLE_USE_LARGE_FILTER);
	}
/*
	else if (sr->nSampleRate == 44100) {
		int nPPM44100RX = 0;
		int nPPM44100TX = 0;
		sr->pResampleRX   = resample_new(sr->nBufSize, (8000.0  / 44100.0) * (double)(1000000 - nPPM44100RX) / 1000000.0, TRUE, RESAMPLE_USE_LARGE_FILTER);
		sr->pResampleRsId = resample_new(sr->nBufSize, (11025.0 / 44100.0) * (double)(1000000 - nPPM44100RX) / 1000000.0, TRUE, RESAMPLE_USE_LARGE_FILTER);
		sr->pResampleTX   = resample_new(sr->nBufSize, (44100.0 /  8000.0) * (double)(1000000 + nPPM44100TX) / 1000000.0, TRUE, RESAMPLE_USE_LARGE_FILTER);
	}
*/
}

void samplerate_init(SampleRateCfg *sr, int nBufSize)
{
	memset(sr, 0, sizeof(SampleRateCfg));
	sr->nBufSize = nBufSize;
	samplerate_load(sr);
	UpdateResamplers(sr);
}

void samplerate_destroy(SampleRateCfg *sr)
{
	resample_free(sr->pResampleRX);
	resample_free(sr->pResampleRsId);
	resample_free(sr->pResampleTX);
	memset(sr, 0, sizeof(SampleRateCfg));
}

/// Load sample rate configuration from registry.
/// If the registry is empty, add default values
extern void samplerate_load(SampleRateCfg *sr);
/// Set default sample rate configuration
extern void samplerate_load_defaults(SampleRateCfg *sr);
/// Store sample rate configuration in the registry
extern void samplerate_store(SampleRateCfg *sr);

#define ID_LABEL_SAMPLERATE 101
#define ID_LABEL_RX			102
#define ID_LABEL_TX			103
#define ID_LABEL_STATUS		104
#define ID_SAMPLERATE_8000	106
#define ID_SAMPLERATE_11025	107
#define ID_EDIT_RX			201
#define ID_EDIT_TX			202
#define ID_MEASURE_RX		301
#define ID_MEASURE_TX		302

enum {
	CALIBRATION_STATE_NONE = 0,		// No calibration is running.
	CALIBRATION_STATE_RX = 1,		// RX calibration is running.
	CALIBRATION_STATE_TX = 2,		// TX calibration is running.
	CALIBRATION_STATE_CANCEL = -1,	// Cancel, but do not close window
	CALIBRATION_STATE_EXIT = -2,	// Cancel and close the window
};

static void ReadValues(HWND hWnd, SampleRateCfg *sr)
{
	HWND   hEditRX  = GetDlgItem(hWnd, ID_EDIT_RX);
	HWND   hEditTX  = GetDlgItem(hWnd, ID_EDIT_TX);
	TCHAR  buf[80];
	int    value;
	GetWindowText(hEditRX, buf, 80);
	value = _ttoi(buf);
	if (value < -100000)
		value = -100000;
	else if (value > 100000)
		value = 100000;
	if (sr->nSampleRate == 8000)
		sr->nPPM8000RX = value;
	else
		sr->nPPM11025RX = value;
	GetWindowText(hEditTX, buf, 80);
	value = _ttoi(buf);
	if (value < -100000)
		value = -100000;
	else if (value > 100000)
		value = 100000;
	if (sr->nSampleRate == 8000)
		sr->nPPM8000TX = value;
	else
		sr->nPPM11025TX = value;
}

static void UpdateUI(HWND hWnd, SampleRateCfg *sr)
{
	HWND hLabelStatus  = GetDlgItem(hWnd, ID_LABEL_STATUS);
	HWND hRadio1	   = GetDlgItem(hWnd, ID_SAMPLERATE_8000);
	HWND hRadio2	   = GetDlgItem(hWnd, ID_SAMPLERATE_11025);
	HWND hEditRX	   = GetDlgItem(hWnd, ID_EDIT_RX);
	HWND hEditTX	   = GetDlgItem(hWnd, ID_EDIT_TX);
	HWND hButtonTX	   = GetDlgItem(hWnd, ID_MEASURE_TX);
	HWND hButtonRX	   = GetDlgItem(hWnd, ID_MEASURE_RX);
	HWND hButtonOK	   = GetDlgItem(hWnd, IDOK);
	BOOL bEnable	   = sr->pTemp->nCalibrationState == CALIBRATION_STATE_NONE;
	TCHAR buf[1024];

	EnableWindow(hRadio1, bEnable);
	EnableWindow(hRadio2, bEnable);
	EnableWindow(hEditRX, bEnable);
	EnableWindow(hEditTX, bEnable);
	EnableWindow(hButtonOK, bEnable);

	EnableWindow(hButtonRX, bEnable || sr->pTemp->nCalibrationState == CALIBRATION_STATE_RX);
	EnableWindow(hButtonTX, bEnable || sr->pTemp->nCalibrationState == CALIBRATION_STATE_TX);
	SendMessage(hButtonRX, BM_SETCHECK, sr->pTemp->nCalibrationState == CALIBRATION_STATE_RX, 0);
	SendMessage(hButtonTX, BM_SETCHECK, sr->pTemp->nCalibrationState == CALIBRATION_STATE_TX, 0);
	SetWindowText(hButtonRX, (sr->pTemp->nCalibrationState == CALIBRATION_STATE_RX) ? _T("Cancel RX") : _T("Measure RX"));
	SetWindowText(hButtonTX, (sr->pTemp->nCalibrationState == CALIBRATION_STATE_TX) ? _T("Cancel TX") : _T("Measure TX"));

	SetWindowText(hLabelStatus, _T(""));

	SendMessage(hRadio1, BM_SETCHECK, sr->nSampleRate == 8000, 0);
	SendMessage(hRadio2, BM_SETCHECK, sr->nSampleRate == 11025, 0);

	_stprintf(buf, _T("%d"), (sr->nSampleRate == 8000) ? sr->nPPM8000RX : sr->nPPM11025RX);
	SetWindowText(hEditRX,  buf);
	_stprintf(buf, _T("%d"), (sr->nSampleRate == 8000) ? sr->nPPM8000TX : sr->nPPM11025TX);
	SetWindowText(hEditTX,  buf);
}

static BOOL IsTimeEnd(HWND hWnd, SampleRateCfg *sr)
{
	DWORD nTickDelta = GetTickCount() - sr->pTemp->nCalibrationTickCountStart;
	int   nSeconds   = nTickDelta / 1000;
	int   nSecondsRemaining;
	if (nSeconds > sr->pTemp->nCalibrationSecondsTotal)
		return TRUE;
	nSecondsRemaining = sr->pTemp->nCalibrationSecondsTotal - nSeconds;
	if (nSecondsRemaining != sr->pTemp->nCalibrationSecondsRemaining) {
		// format message
		TCHAR buf[1024];
		HWND hLabel  = GetDlgItem(hWnd, ID_LABEL_STATUS);
		int  nBuffers = (sr->pTemp->nCalibrationBuffers == 0) ? 1 : sr->pTemp->nCalibrationBuffers;
		if (sr->nSampleRate == 8000)
			sr->pTemp->nCalibrationLastPPM = 1000000 - nTickDelta *  4000 / nBuffers;
		else
			sr->pTemp->nCalibrationLastPPM = 1000000 - nTickDelta * 11025 / (nBuffers << 1);
		_stprintf(buf, _T("%d seconds remaining, ppm: %d"), nSecondsRemaining, sr->pTemp->nCalibrationLastPPM);
		SetWindowText(hLabel,  buf);
	}
	sr->pTemp->nCalibrationSecondsRemaining = nSecondsRemaining;
	return FALSE;
}

static void DoCalibrationRX(HWND hWnd, SampleRateCfg *sr)
{
	MSG  msg;
	BOOL bEndDialog;
	s_SndModem.bSampleRateCalibration	= TRUE;
	sr->pTemp->nCalibrationBuffers		= 0;
	sr->pTemp->nCalibrationState		= CALIBRATION_STATE_RX;
	UpdateUI(hWnd, sr);
//	sr->nCalibrationSecondsTotal		= 10 * 60;
	sr->pTemp->nCalibrationSecondsTotal	= 3 * 60;
//	sr->nCalibrationSecondsTotal		= 10;
	sr->pTemp->nCalibrationLastPPM		= 0;
	sr->pTemp->nCalibrationSecondsRemaining	= -1;
	sr->pTemp->nCalibrationTickCountStart	= GetTickCount();
	sndmodem_start_recording(&s_SndModem);
	while (sr->pTemp->nCalibrationState == CALIBRATION_STATE_RX && ! IsTimeEnd(hWnd, sr) && GetMessage(&msg, NULL, 0, 0) > 0) {
		TranslateMessage(&msg);
		DispatchMessage(&msg);
#ifdef _WIN32_WCE
		SystemIdleTimerReset();
#endif /* _WIN32_WCE */
	}
	if (sr->pTemp->nCalibrationState == CALIBRATION_STATE_RX && sr->pTemp->nCalibrationSecondsRemaining == 0) {
		if (sr->nSampleRate == 8000)
			sr->nPPM8000RX = sr->pTemp->nCalibrationLastPPM;
		else
			sr->nPPM11025RX = sr->pTemp->nCalibrationLastPPM;
	}
	sndmodem_stop_recording(&s_SndModem, FALSE);
	bEndDialog = sr->pTemp->nCalibrationState == CALIBRATION_STATE_EXIT;
	sr->pTemp->nCalibrationState = CALIBRATION_STATE_NONE;
	if (bEndDialog) {
		SetWindowLong(hWnd, GWL_USERDATA, 0);
		EndDialog(hWnd, IDCANCEL);
	}
	UpdateUI(hWnd, sr);
}

static void DoCalibrationTX(HWND hWnd, SampleRateCfg *sr)
{
	MSG  msg;
	BOOL bEndDialog;
	s_SndModem.bSampleRateCalibration	= TRUE;
	sr->pTemp->nCalibrationBuffers		= 0;
	sr->pTemp->nCalibrationState		= CALIBRATION_STATE_TX;
	UpdateUI(hWnd, sr);
	sr->pTemp->nCalibrationSecondsTotal	= 3 * 60;
//	sr->nCalibrationSecondsTotal		= 10;
	sr->pTemp->nCalibrationLastPPM		= 0;
	sr->pTemp->nCalibrationSecondsRemaining	= -1;
	sr->pTemp->nCalibrationTickCountStart = GetTickCount();
	sndmodem_start_playing(&s_SndModem, FALSE);
	while (sr->pTemp->nCalibrationState == CALIBRATION_STATE_TX && ! IsTimeEnd(hWnd, sr) && GetMessage(&msg, NULL, 0, 0) > 0) {
		TranslateMessage(&msg);
		DispatchMessage(&msg);
#ifdef _WIN32_WCE
		SystemIdleTimerReset();
#endif /* _WIN32_WCE */
	}
	if (sr->pTemp->nCalibrationState == CALIBRATION_STATE_TX && sr->pTemp->nCalibrationSecondsRemaining == 0) {
		if (sr->nSampleRate == 8000)
			sr->nPPM8000TX = sr->pTemp->nCalibrationLastPPM;
		else
			sr->nPPM11025TX = sr->pTemp->nCalibrationLastPPM;
	}
	bEndDialog = sr->pTemp->nCalibrationState == CALIBRATION_STATE_EXIT;
	sndmodem_stop_playing(&s_SndModem);
	sr->pTemp->nCalibrationState = CALIBRATION_STATE_NONE;
	if (bEndDialog) {
		SetWindowLong(hWnd, GWL_USERDATA, 0);
		EndDialog(hWnd, IDCANCEL);
	}
	UpdateUI(hWnd, sr);
}

static INT_PTR CALLBACK samplerate_dlgproc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	DlgTemplate	  *tmpl = (uMsg == WM_INITDIALOG) ? (DlgTemplate*)lParam : (DlgTemplate*)GetWindowLong(hwnd, GWL_USERDATA);
	SampleRateCfg *sr   = (tmpl == 0) ? 0 : (SampleRateCfg*)tmpl->pData;
	int            res;

	if (uMsg == WM_INITDIALOG && sr != 0)
		UpdateUI(hwnd, sr);

	res = dlggen_dlgproc(hwnd, uMsg, wParam, lParam);
	if (res >= 0)
		return res;

	if (sr == 0)
		return FALSE;

	if (uMsg == WM_COMMAND) {
		int nCmd = LOWORD(wParam);
		if (sr->pTemp->nCalibrationState > 0) {
			if (nCmd == ID_MEASURE_RX || nCmd == ID_MEASURE_TX)
				sr->pTemp->nCalibrationState = CALIBRATION_STATE_CANCEL;
			else if (nCmd == IDCANCEL)
				sr->pTemp->nCalibrationState = CALIBRATION_STATE_EXIT;
		} else if (sr->pTemp->nCalibrationState == 0) {
			if (nCmd == ID_SAMPLERATE_8000) {
				ReadValues(hwnd, sr);
				sr->nSampleRate = 8000;
				UpdateUI(hwnd, sr);
			} else if (nCmd == ID_SAMPLERATE_11025) {
				ReadValues(hwnd, sr);
				sr->nSampleRate = 11025;
				UpdateUI(hwnd, sr);
			} else if (nCmd == ID_MEASURE_RX)
				DoCalibrationRX(hwnd, sr);
			else if (nCmd == ID_MEASURE_TX)
				DoCalibrationTX(hwnd, sr);
			else if (nCmd == IDOK || nCmd == IDCANCEL) {
				if (nCmd == IDOK)
					ReadValues(hwnd, sr);
				SetWindowLong(hwnd, GWL_USERDATA, 0);
				EndDialog(hwnd, nCmd);
				return 0;
			}
		}
	}

    return FALSE;
}

BOOL samplerate_edit(SampleRateCfg *sr)
{
	DlgTemplate tmpl;
	int x = 0;
	int y = 2;
	int linewidth  = 130;
	int lineheight = 12;
	int lineinc    = 14;
	int res;

	dlggen_create(&tmpl, _T("Sample Rate correction"), DLGGEN_WINDOW_STYLE, DLGGEN_WINDOW_STYLE_EX,
		CW_USEDEFAULT, CW_USEDEFAULT, 110, 200, _T("Tahoma"), 9);
	tmpl.nEntries	    = 2;
	tmpl.nEntryFirstID  = ID_EDIT_RX;

	dlggen_add_static(&tmpl, _T("Sampling rate [samples per second]"), WS_CHILD | WS_VISIBLE, 0,
		x, y, linewidth, lineheight, ID_LABEL_SAMPLERATE);
	y += lineinc;
	dlggen_add_button(&tmpl, _T("8000"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON, 0, 
		x, y, 50, lineheight, ID_SAMPLERATE_8000);
	dlggen_add_button(&tmpl, _T("11025"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON, 0, 
		x + linewidth / 2 + 5, y, 50, lineheight, ID_SAMPLERATE_11025);
	y += lineinc;
	dlggen_add_static(&tmpl, _T("Sampling rate correction"), WS_CHILD | WS_VISIBLE, 0,
		x, y, linewidth, lineheight, ID_LABEL_SAMPLERATE);
	y += lineinc;
	dlggen_add_static(&tmpl, _T("RX correction [+-ppm]:"), WS_CHILD | WS_VISIBLE, 0,
		x, y, 75, 10, ID_LABEL_RX);
	dlggen_add_edit_box(&tmpl, _T(""), DLGGEN_ENTRY_STYLE | ES_RIGHT, DLGGEN_ENTRY_STYLE_EX,
		80, y, 40, 10, ID_EDIT_RX);
	y += lineinc;
	dlggen_add_static(&tmpl, _T("TX correction [+-ppm]:"), WS_CHILD | WS_VISIBLE, 0,
		x, y, 75, 10, ID_LABEL_TX);
	dlggen_add_edit_box(&tmpl, _T(""), DLGGEN_ENTRY_STYLE | ES_RIGHT, DLGGEN_ENTRY_STYLE_EX,
		80, y, 40, 10, ID_EDIT_TX);
	y += lineinc;

	dlggen_add_button(&tmpl, _T("Measure RX"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_CHECKBOX | BS_PUSHLIKE,
		x, x, y, linewidth / 2 - 5, lineheight, ID_MEASURE_RX);
	dlggen_add_button(&tmpl, _T("Measure TX"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_CHECKBOX | BS_PUSHLIKE,
		x, x + linewidth / 2 + 5, y, linewidth / 2 - 5, lineheight, ID_MEASURE_TX);
	y += lineinc;
	dlggen_add_static(&tmpl, _T(""), WS_CHILD | WS_VISIBLE, 0,
		5, y, 300, 10, ID_LABEL_STATUS);

	dlggen_add_okcancel(&tmpl);

	tmpl.pData = sr;
	resample_free(sr->pResampleRX);
	resample_free(sr->pResampleRsId);
	resample_free(sr->pResampleTX);
	sr->pResampleRX = 0;
	sr->pResampleRsId = 0;
	sr->pResampleTX = 0;
	sr->pTemp = (SampleRateTemp*)malloc(sizeof(SampleRateTemp));
	sr->pTemp->nSampleRate		 = sr->nSampleRate;
	sr->pTemp->nPPM8000RX		 = sr->nPPM8000RX;
	sr->pTemp->nPPM8000TX		 = sr->nPPM8000TX;
	sr->pTemp->nPPM11025RX		 = sr->nPPM11025RX;
	sr->pTemp->nPPM11025TX		 = sr->nPPM11025TX;
	sr->pTemp->nCalibrationState = CALIBRATION_STATE_NONE;

	res = dlggen_dialog_box(&tmpl, g_hInst, s_hWndMain, samplerate_dlgproc);
	if (res == IDCANCEL) {
		// rollback changes
		sr->nSampleRate	= sr->pTemp->nSampleRate;
		sr->nPPM8000RX	= sr->pTemp->nPPM8000RX;
		sr->nPPM8000TX	= sr->pTemp->nPPM8000TX;
		sr->nPPM11025RX	= sr->pTemp->nPPM11025RX;
		sr->nPPM11025TX	= sr->pTemp->nPPM11025TX;
	}
	free(sr->pTemp);
	sr->pTemp = 0;
	UpdateResamplers(sr);
	return res;
}

void samplerate_load(SampleRateCfg *sr)
{
	HKEY  hKeySampleRate = 0;
	DWORD dwType		 = REG_DWORD;
	DWORD dwSize		 = 4;
	BOOL  bValid		 = TRUE;

	samplerate_load_defaults(sr);

	if (RegOpenKeyEx(HKEY_CURRENT_USER, _T("Software\\OK1IAK\\PocketDigi\\SampleRate"), 0, 
		KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE | KEY_READ, &hKeySampleRate) != ERROR_SUCCESS)
		return;

	bValid &= RegQueryValueEx(hKeySampleRate, _T("SampleRate"), 0, &dwType, (LPBYTE)&sr->nSampleRate, &dwSize) == ERROR_SUCCESS &&
		dwType == REG_DWORD && dwSize == 4 && (sr->nSampleRate == 8000 || sr->nSampleRate == 11025);
	bValid &= RegQueryValueEx(hKeySampleRate, _T("PPM8000RX"), 0, &dwType, (LPBYTE)&sr->nPPM8000RX, &dwSize) == ERROR_SUCCESS &&
		dwType == REG_DWORD && dwSize == 4 && sr->nPPM8000RX > -100000 && sr->nPPM8000RX < 100000;
	bValid &= RegQueryValueEx(hKeySampleRate, _T("PPM8000TX"), 0, &dwType, (LPBYTE)&sr->nPPM8000TX, &dwSize) == ERROR_SUCCESS &&
		dwType == REG_DWORD && dwSize == 4 && sr->nPPM8000TX > -100000 && sr->nPPM8000TX < 100000;
	bValid &= RegQueryValueEx(hKeySampleRate, _T("PPM11025RX"), 0, &dwType, (LPBYTE)&sr->nPPM11025RX, &dwSize) == ERROR_SUCCESS &&
		dwType == REG_DWORD && dwSize == 4 && sr->nPPM11025RX > -100000 && sr->nPPM11025RX < 100000;
	bValid &= RegQueryValueEx(hKeySampleRate, _T("PPM11025TX"), 0, &dwType, (LPBYTE)&sr->nPPM11025TX, &dwSize) == ERROR_SUCCESS &&
		dwType == REG_DWORD && dwSize == 4 && sr->nPPM11025TX > -100000 && sr->nPPM11025TX < 100000;

	if (! bValid)
		samplerate_load_defaults(sr);

	RegCloseKey(hKeySampleRate);
}

void samplerate_load_defaults(SampleRateCfg *sr)
{
	sr->nSampleRate = 8000;
	sr->nPPM8000RX	= 0;
	sr->nPPM8000TX	= 0;
	sr->nPPM11025RX	= 0;
	sr->nPPM11025TX	= 0;
}

void samplerate_store(SampleRateCfg *sr)
{
	HKEY  hKeySampleRate = 0;
	DWORD dwDisposition  = 0;

	if (RegCreateKeyEx(HKEY_CURRENT_USER, _T("Software\\OK1IAK\\PocketDigi\\SampleRate"), 0, 0,
		REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, 0, &hKeySampleRate, &dwDisposition) != ERROR_SUCCESS)
		return;

	RegSetValueEx(hKeySampleRate, _T("SampleRate"), 0, REG_DWORD, (LPBYTE)&sr->nSampleRate, 4);
	RegSetValueEx(hKeySampleRate, _T("PPM8000RX"),  0, REG_DWORD, (LPBYTE)&sr->nPPM8000RX,  4);
	RegSetValueEx(hKeySampleRate, _T("PPM8000TX"),  0, REG_DWORD, (LPBYTE)&sr->nPPM8000TX,  4);
	RegSetValueEx(hKeySampleRate, _T("PPM11025RX"), 0, REG_DWORD, (LPBYTE)&sr->nPPM11025RX, 4);
	RegSetValueEx(hKeySampleRate, _T("PPM11025TX"), 0, REG_DWORD, (LPBYTE)&sr->nPPM11025TX, 4);

	RegCloseKey(hKeySampleRate);
}
