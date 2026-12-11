#ifndef __main_h
#define __main_h

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#include "trx.h"
#include "dxinfo.h"

#define CHANNELS_MAX 10
extern Trx*			s_aChannels[CHANNELS_MAX];
extern int			s_iChannelActive;

extern HINSTANCE	g_hInst;
extern HWND			s_hWndMain;
extern UINT			s_iTXMode;
extern BOOL			s_bEnableMenuUpdate;
extern BOOL			s_bIsSmartPhone;

extern DxInfo		s_DxInfo;

extern BOOL main_pretranslate_message(MSG *msg);
extern void	UpdateMenuChannels();
extern void UpdateMainMenuBar(int nState);
extern void ShowMessageOverloaded();
extern void ResetIdleCounter();

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __main_h */
