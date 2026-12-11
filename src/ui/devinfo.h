#ifndef __DEVINFO_H
#define __DEVINFO_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

extern void ExpandSysInfo(HWND hListBox);
extern void ExpandDeviceCaps(HWND hListBox);
extern void ExpandSoundInfo(HWND hListBox);
extern BOOL devinfo_write_to_file(HWND hWnd, TCHAR *szPath);
extern void devinfo_show();

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MACRO_H */
