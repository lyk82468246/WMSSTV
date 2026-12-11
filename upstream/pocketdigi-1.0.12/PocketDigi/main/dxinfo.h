#pragma once

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#include "trx.h"
#include "qsodata.h"
#include "stninfo.h"
#include "../../dxccdb/dxccdb.h"

typedef struct _DxInfo		DxInfo;

struct _DxInfo
{
	DXCCHeader	*pDXCCHeader;
	int			 nDXCCSize;
	/// My latitude / longitude is derived from my call or my locator.
	float		 fMyLatitude;
	float		 fMyLongitude;
	/// QSO to be resolved
	QsoInfo		*pQSO;
};

extern DxInfo*		dxinfo_new(StnInfo *pStation);
extern void			dxinfo_free(DxInfo *info);

extern BOOL			dxinfo_init(DxInfo *info, StnInfo *pStation);
extern void			dxinfo_destroy(DxInfo *info);

extern BOOL			dxinfo_show(HWND hWndParent, DxInfo *info, QsoInfo *pQSO);
extern BOOL			dxinfo_show_current(HWND hWndParent, DxInfo *info);

#ifdef __cplusplus
}
#endif /* __cplusplus */
