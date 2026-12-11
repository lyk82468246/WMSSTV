#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <windows.h>
#include <tchar.h>

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

#include <commctrl.h>
#include <commdlg.h>

#ifndef INT_PTR
#define INT_PTR int
#endif

#ifndef UINT_PTR
#define UINT_PTR UINT
#endif

#ifdef _WIN32_WCE
	#define _ASSERT(x) 
#else
	#include <assert.h>
	#include <crtdbg.h>
#endif /* _WIN32_WCE */

#ifdef _WIN32_WCE
    #ifdef WIN32_PLATFORM_PSPC
		#include "platform/wm_shell_compat.h"
	#endif /* WIN32_PLATFORM_PSPC */
	#ifdef WIN32_PLATFORM_HPCPRO
	extern void* calloc(size_t num, size_t size);
	extern int   islower(int c);
	extern int   isupper(int c);
	extern int   isalpha(int c);
	extern int   isalnum(int c);
	#endif /* WIN32_PLATFORM_HPCPRO */
#else /* _WIN32_WCE */
	#include <stdio.h>
#endif /* _WIN32_WCE */

extern void GetDesktopWindowRect(RECT *pRect);
extern BOOL GetPocketDigiDir(TCHAR *szPath);

extern void CenterWindowOnWindow(HWND hWnd, HWND hOther);
extern void CenterWindowOnDesktop(HWND hWnd);
extern void CenterWindowOnParent(HWND hWnd);

extern LONG Reg_DeleteKey(HKEY hkey, LPCTSTR lpszSubKey, BOOL bRecurse);

extern char*    RemoveWhiteSpacesLeftA		(char    *szText);
extern wchar_t* RemoveWhiteSpacesLeftW		(wchar_t *szText);
extern char*    RemoveWhiteSpacesRightA		(char    *szText);
extern wchar_t* RemoveWhiteSpacesRightW		(wchar_t *szText);
extern char*    RemoveWhiteSpacesLeftRightA	(char    *szText);
extern wchar_t* RemoveWhiteSpacesLeftRightW	(wchar_t *szText);

#ifdef _UNICODE
#define RemoveWhiteSpacesLeft		RemoveWhiteSpacesLeftW
#define RemoveWhiteSpacesRight		RemoveWhiteSpacesRightW
#define RemoveWhiteSpacesLeftRight	RemoveWhiteSpacesLeftRightW
#else
#define RemoveWhiteSpacesLeft		RemoveWhiteSpacesLeftA
#define RemoveWhiteSpacesRight		RemoveWhiteSpacesRightA
#define RemoveWhiteSpacesLeftRight	RemoveWhiteSpacesLeftRightA
#endif

#ifdef __cplusplus
} // extern "C"
#endif
