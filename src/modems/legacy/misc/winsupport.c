#include "winsupport.h"

#ifdef WIN32_PLATFORM_HPCPRO

__inline void* calloc(size_t num, size_t size)
{
	void *ptr = malloc(num * size);
	if (ptr == 0)
		return 0;
	memset(ptr, 0, num * size);
	return ptr;
}

__inline int islower(int c)
{
	return c >= 'a' && c <= 'z';
}

__inline int isupper(int c)
{
	return c >= 'A' && c <= 'Z';
}

__inline int isalpha(int c)
{
	return islower(c) || isupper(c);
}

__inline int isalnum(int c)
{
	return isalpha(c) || (c >= '0' && c <= '9');
}

#endif /* WIN32_PLATFORM_HPCPRO */


BOOL GetPocketDigiDir(TCHAR *szPath)
{

#ifdef WIN32_PLATFORM_PSPC

	if (! SHGetSpecialFolderPath(0l, szPath, CSIDL_PERSONAL, TRUE))
		return FALSE;
	_tcscat(szPath, _T("\\PocketDigi"));
	CreateDirectory(szPath, 0);
	return TRUE;

#else WIN32_PLATFORM_PSPC

	HKEY	hKey;
	DWORD	dwType = REG_SZ;
	DWORD	dwSize = MAX_PATH;
	BOOL	bRes   = FALSE;

	if (RegOpenKeyEx(HKEY_CURRENT_USER, _T("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders"), 
			0, KEY_READ, &hKey) != ERROR_SUCCESS)
		return FALSE;

	bRes = RegQueryValueEx(hKey, _T("Personal"),  0, &dwType, (LPBYTE)szPath, &dwSize) == ERROR_SUCCESS;
	RegCloseKey(hKey);

	if (bRes) {
		_tcscat(szPath, _T("\\PocketDigi"));
		CreateDirectory(szPath, 0);
	}

	return bRes;

#endif /* WIN32_PLATFORM_PSPC */
}

void GetDesktopWindowRect(RECT *pRect)
{
#ifdef WIN32_PLATFORM_HPCPRO
	pRect->left   = 0;
	pRect->top    = 0;
	pRect->right  = 640;
	pRect->bottom = 480;
#else /* WIN32_PLATFORM_HPCPRO */
	GetClientRect(GetDesktopWindow(), pRect);
#endif /* WIN32_PLATFORM_HPCPRO */
}

void CenterWindowOnWindow(HWND hWnd, HWND hOther)
{
	RECT rcP,rc;
	if (hOther == 0)
		return;
	GetWindowRect(hOther, &rcP);
	GetWindowRect(hWnd, &rc);
	rcP.right	-= rcP.left;
	rcP.bottom	-= rcP.top;
	rc.right	-= rc.left;
	rc.bottom	-= rc.top;
	SetWindowPos(hWnd, NULL, (rcP.right/2)-(rc.right/2), (rcP.bottom/2)-(rc.bottom/2), 0, 0, SWP_NOSIZE);
}

#ifndef WIN32_PLATFORM_HPCPRO
void CenterWindowOnDesktop(HWND hWnd)
{
	CenterWindowOnWindow(hWnd, GetDesktopWindow());
}
#endif /* WIN32_PLATFORM_HPCPRO */

void CenterWindowOnParent(HWND hWnd)
{
/*
	RECT rcThis, rcParent;
	HWND hParent = GetParent(hWnd);
	if (hParent == 0)
		return;
	GetWindowRect(hWnd,		&rcThis);
	GetWindowRect(hParent,	&rcParent);
	SetWindowPos(hWnd, HWND_TOP, (rcP.right/2)-(rc.right/2), (rcP.bottom/2)-(rc.bottom/2), 0, 0, SWP_NOSIZE);
*/
}

LONG Reg_DeleteKey(HKEY hkey, LPCTSTR lpszSubKey, BOOL bRecurse)
{
    /* Open the sub-key. */
    HKEY    hkeySub;
    LONG    lRet = RegOpenKeyEx(hkey, lpszSubKey, 0, 
                                          KEY_READ | KEY_WRITE, &hkeySub);
    if(lRet == ERROR_SUCCESS)
    {
        /* Enumerate all of the decendents of this child. */
        for(; lRet == ERROR_SUCCESS; )
        {
            FILETIME    time;
            TCHAR       szChildKey[MAX_PATH + 1];
            DWORD       dwSize = sizeof(szChildKey) / sizeof(szChildKey[0]);
            lRet = RegEnumKeyEx(hkeySub, 0, szChildKey, &dwSize, 
                                                  NULL, NULL, NULL, &time);
            if(lRet != ERROR_SUCCESS)
            {
                if(lRet == ERROR_NO_MORE_ITEMS)
                {
                    /* The enumeration is complete, so break main 
                     * loop, but indicate success.
                     */
                    lRet = ERROR_SUCCESS;
                    break;
                }
            }
            else
            {
                if(!bRecurse)
                {
                  /* Can't delete keys with children, unless requested to. */
                    lRet = ERROR_KEY_HAS_CHILDREN;
                }
                else
                {
                    /* Recursively delete this child. */
                    lRet = Reg_DeleteKey(hkeySub, szChildKey, bRecurse);
                }
            }
        }
        /* Close the sub-key. */
        RegCloseKey(hkeySub);
        /* Delete the sub-key. */
        if(lRet == ERROR_SUCCESS)
        {
            lRet = RegDeleteKey(hkey, lpszSubKey);
       }
    }
    return lRet;
}

char* RemoveWhiteSpacesLeftA(char *szText)
{
	unsigned int i, len;

	if (szText == 0 || *szText == 0)
		return szText;
	
	len = strlen(szText);
	for (i = 0; i < len; ++ i)
		if (szText[i] != ' ' && szText[i] != '\t')
			break;
	
	memmove(szText, szText + i, len + 1 - i);
	return szText;
}

wchar_t* RemoveWhiteSpacesLeftW(wchar_t *szText)
{
	unsigned int i, len;

	if (szText == 0 || *szText == 0)
		return szText;
	
	len = wcslen(szText);
	for (i = 0; i < len; ++ i)
		if (szText[i] != ' ' && szText[i] != '\t')
			break;

	memmove(szText, szText + i, (len + 1 - i) << 1);
	return szText;
}

char* RemoveWhiteSpacesRightA(char *szText)
{
	int   i;
	char *p = szText;

	if (szText == 0)
		return szText;
	
	for (i = (int)strlen(szText) - 1, p += i; i >= 0 && (*p == ' ' || *p == '\t'); -- i, -- p)
		*p = 0;
	
	return szText;
}

wchar_t* RemoveWhiteSpacesRightW(wchar_t *szText)
{
	int      i;
	wchar_t *p = szText;

	if (szText == 0)
		return szText;
	
	for (i = (int)wcslen(szText) - 1, p += i; i >= 0 && (*p == ' ' || *p == '\t'); -- i, -- p)
		*p = 0;
	
	return szText;
}

char* RemoveWhiteSpacesLeftRightA(char *szText)
{
	RemoveWhiteSpacesRightA(szText);
	return RemoveWhiteSpacesLeftA(szText);
}

wchar_t* RemoveWhiteSpacesLeftRightW(wchar_t *szText)
{
	RemoveWhiteSpacesRightW(szText);
	return RemoveWhiteSpacesLeftW(szText);
}
