#include <windows.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <tchar.h>

#include "../../dxccdb/dxccdb.h"

#ifdef _WIN32_WCE
	#define _ASSERT(x) 
#else
	#include <assert.h>
	#include <crtdbg.h>
#endif /* _WIN32_WCE */

static const char* GetString(const void *pData, int idx)
{
	if (idx == 0)
		return "";
	return (char*)pData + idx;
}

LPCTSTR GetContinentString(Continent continent)
{
	switch (continent) {
	case CONTINENT_AF:
		return _T("AF");
	case CONTINENT_AN:
		return _T("AN");
	case CONTINENT_AS:
		return _T("AS");
	case CONTINENT_EU:
		return _T("EU");
	case CONTINENT_NA:
		return _T("NA");
	case CONTINENT_OC:
		return _T("OC");
	case CONTINENT_SA:
		return _T("SA");
	case CONTINENT_INVALID:
	default:
		return _T("??");
	}
}

BOOL LocatorToLatitudeLongitude(LPCTSTR loc, float *fLat, float *fLon)
{
	TCHAR c;
	if (_tcslen(loc) < 4)
		return FALSE;

	c = loc[0];
	if (c >= 'a' && c <= 'z')
		c += 'A' - 'a';
	else if (c < 'A' || c > 'Z')
		return FALSE;
	*fLon = -180.0f + 20.0f * (c - 'A');

	c = loc[1];
	if (c >= 'a' && c <= 'z')
		c += 'A' - 'a';
	else if (c < 'A' || c > 'Z')
		return FALSE;
	*fLat = -90.0f + 10.0f * (c - 'A');

	c = loc[2];
	if (c < '0' || c > '9')
		return FALSE;
	*fLon += 2.0f * (c - '0');

	c = loc[3];
	if (c < '0' || c > '9')
		return FALSE;
	*fLat += 1.0f * (c - '0');

	if (_tcslen(loc) == 4) {
		*fLon += 1.0f;
		*fLat += 0.5f;
		return TRUE;
	}

	if (_tcslen(loc) != 6)
		return FALSE;

	c = loc[4];
	if (c >= 'a' && c <= 'z')
		c += 'A' - 'a';
	else if (c < 'A' || c > 'Z')
		return FALSE;
	*fLon += ((float)(c - 'A') + 1.0f) / 12.0f;

	c = loc[5];
	if (c >= 'a' && c <= 'z')
		c += 'A' - 'a';
	else if (c < 'A' || c > 'Z')
		return FALSE;
	*fLat += ((float)(c - 'A') + 0.5f) / 24.0f;

	return TRUE;
}

/// http://www.movable-type.co.uk/scripts/latlong.html
/// distance: Haversine formula
/// Earth radius is 6335.437km at equator and 6399.592km at poles.
/// Using an average leads to an error of approximately 0.5%
void CalculateBearingAndDistance(float fLat, float fLon, float fLat2, float fLon2, float *fDistance, float *fBearing)
{
	float fToRad = 0.017453292519943295769236907684886f;
	float fToDeg = 57.295779513082320876798154814105f;
	double u, v, a;
	fLat  *= fToRad;
	fLon  *= fToRad;
	fLat2 *= fToRad;
	fLon2 *= fToRad;
	u = sin(0.5f * (fLat2 - fLat));
	v = sin(0.5f * (fLon2 - fLon));
	a = u * u + cos(fLat) * cos(fLat2) * v * v;
	*fDistance = (float)(2.0 * 6372.795 * /* Earth diameter */ atan2(sqrt(a), sqrt(1.0 - a)));
	*fBearing  = (float)(atan2(sin(fLon2 - fLon) * cos(fLat2), 
		cos(fLat) * sin(fLat2) - sin(fLat) * cos(fLat2) * cos(fLon2 - fLon)) * fToDeg);
	if (*fBearing < 0)
		*fBearing += 360.0f;
}

static int PrefixLookup(const void *pData, const char *szPrefix, int c1, int c2)
{
	DXCCHeader *pHeader	  = (DXCCHeader*)pData;
	short	   *pIndex		  = (short*)((char*)pData + pHeader->m_nPrefixTableIndex);
	short	   *pPrefixTable = (short*)((char*)pData + pHeader->m_nPrefixTableStart);
	int			iLow, iHigh;

	_ASSERT((c1 >= 'A' && c1 <= 'Z') || (c1 >= '0' && c1 <= '9'));
	_ASSERT((c2 >= 'A' && c2 <= 'Z') || (c2 >= '0' && c2 <= '9') || c2 == 0);
	c1 = (c1 >= 'A' && c1 <= 'Z') ? (c1 - 'A' + 10) : (c1 - '0');
	c2 = (c2 == 0) ? 0 : ((c2 >= 'A' && c2 <= 'Z') ? (c2 - 'A' + 11) : (c2 - '0' + 1));
	iLow  = (c1 == 0 && c2 == 0) ? 0 : pIndex[c1 * 37 + c2 - 1];
	iHigh = pIndex[c1 * 37 + c2];

	// Binary search in the prefix table
	if (iLow == iHigh)
		return -1;

	-- iHigh;
	while (iLow + 1 < iHigh) {
		int         iMid      = (iLow + iHigh) >> 1;
		const char *szPrefix2 = GetString(pData, pPrefixTable[iMid << 1]);
		_ASSERT(iMid > iLow && iMid < iHigh);

		if (strcmp(szPrefix, szPrefix2) >= 0)
			iLow  = iMid;
		else
			iHigh = iMid;
	}

	{
		const char *szPrefixLow  = GetString(pData, pPrefixTable[iLow  << 1]);
		const char *szPrefixHigh = GetString(pData, pPrefixTable[iHigh << 1]);
		int         nLenLow		 = (int)strlen(szPrefixLow);
		int         nLenHigh	 = (int)strlen(szPrefixHigh);

		if (strncmp(szPrefixLow,  szPrefix, nLenLow) == 0)
			return pPrefixTable[(iLow << 1) + 1];
		if (strncmp(szPrefixHigh, szPrefix, nLenHigh) == 0)
			return pPrefixTable[(iHigh << 1) + 1];
	}
	return -1;
}

static BOOL ValidateCall(const char *szPrefix, char *szResult)
{
	int  len = (int)strlen(szPrefix);
	int  i;
	char c;
	if (len > 79)
		return FALSE;
	for (i = 0; i < len; ++ i) {
		c = szPrefix[i];
		if (c >= 'a' && c <= 'z')
			c = c - 'a' + 'A';
		else if (! ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
			return FALSE;
		szResult[i] = c;
	}
	szResult[i] = 0;
	return TRUE;
}

DXCCItem* dxccdb_lookup_raw(const DXCCHeader *pHeader, const char *szCallRaw, char cSuffix)
{
	short	   *pIndex	  = (short*)((char*)pHeader + pHeader->m_nPrefixTableIndex);
	DXCCItem   *pItem	  = (DXCCItem*)((char*)pHeader + pHeader->m_nMasterTableStart);
	char		szCall[81], c1, c2;
	int			iMaster	  = -1;

	if (! ValidateCall(szCallRaw, szCall))
		return 0;

	c1 = szCall[0];
	c2 = szCall[1];

	if (cSuffix >= 'A' && cSuffix <= 'Z')
		cSuffix += 'a' - 'A';
	if (cSuffix != 0 && (cSuffix < 'a' || cSuffix > 'z'))
		return 0;

	if (cSuffix != 0) {
		szCall[1] = cSuffix;
		iMaster = PrefixLookup(pHeader, szCall + 1, c1, c2);
	}
	if (iMaster == -1 && (cSuffix == 0 || cSuffix == 'P' || cSuffix == 'M'))
		iMaster = PrefixLookup(pHeader, szCall + 2, c1, c2);
	if (iMaster == -1) {
		szCall[1] = c2;
		iMaster = PrefixLookup(pHeader, szCall + 1, c1, 0);
	}
	
	_ASSERT(iMaster == -1 || (iMaster >= 0 && iMaster < pHeader->m_nMasterTableStart));
	if (iMaster == -1)
		return 0;

	pItem += iMaster;
	_ASSERT(pItem->m_iDXCCPrefix >= 0 && pItem->m_iDXCCPrefix < pHeader->m_nMasterTableStart);
	_ASSERT(pItem->m_iDXCCSearch >= 0 && pItem->m_iDXCCSearch < pHeader->m_nMasterTableStart);
	_ASSERT(pItem->m_iPrefixList >= 0 && pItem->m_iPrefixList < pHeader->m_nMasterTableStart);
	_ASSERT(pItem->m_iDXCCName   >= 0 && pItem->m_iDXCCName   < pHeader->m_nMasterTableStart);
	_ASSERT(pItem->m_iLocation   >= 0 && pItem->m_iLocation   < pHeader->m_nMasterTableStart);
	_ASSERT(pItem->m_iContinent  >= 0 && pItem->m_iContinent  <= CONTINENT_SA);
	_ASSERT(pItem->m_iCQZone	 >= 0 && pItem->m_iCQZone	  <= 40);
	_ASSERT(pItem->m_iITUZone	 >= 0 && pItem->m_iITUZone	  <= 90);
	printf("DXCCPrefix: %s\r\n", GetString(pHeader, pItem->m_iDXCCPrefix));
	printf("DXCCSearch: %s\r\n", GetString(pHeader, pItem->m_iDXCCSearch));
	printf("PrefixList: %s\r\n", GetString(pHeader, pItem->m_iPrefixList));
	printf("DXCCName:   %s\r\n", GetString(pHeader, pItem->m_iDXCCName));
	printf("Location:   %s\r\n", GetString(pHeader, pItem->m_iLocation));
	printf("Continent:  %s\r\n", GetContinentString((Continent)pItem->m_iContinent));
	printf("CQZone:		%d\r\n", pItem->m_iCQZone);
	printf("ITUZone:	%d\r\n", pItem->m_iITUZone);
	printf("TimeZone:	%f\r\n", (double)pItem->m_iTimeZone / 4.0);
	if (pItem->m_iIOTA != 0)
		printf("IOTA:		%s-%03d\r\n", GetContinentString((Continent)(pItem->m_iIOTA >> 8)), pItem->m_iIOTA & 0xff);
//	short	m_iLatitude;		// -90..81 (two bytes - before / after decimal point)
//	short	m_iLongitude;		// -179..179 (two bytes - before / after decimal point)
	return pItem;
}

extern DXCCItem* dxccdb_lookup(const DXCCHeader *pHeader, LPCTSTR szCall)
{
	char szCallCooked[80];
	char  cSuffix = 0;
	char *token;
	int   len = (int)_tcslen(szCall);
	int   i, j;

	// Skip leading zeros
	for (i = 0; i < len; ++ i) {
		int c = szCall[i];
		if (c != ' ' && c != '\t')
			break;
	}

	// Skip trailing zeros
	for (j = len - 1; j >= i; -- j) {
		int c = szCall[j];
		if (c != ' ' && c != '\t')
			break;
	}

	if (j < i)
		return 0;

	len = j + 1;
	if (len > 78)
		return 0;

	j = 0;
	for (; i < len; ++ i) {
		int c = szCall[i];
		if ((c < 'a' || c > 'z') && (c < 'A' || c > 'Z') && (c < '0' || c > '9') && c != '/')
			return 0;
		szCallCooked[j ++] = (char)c;
	}
	szCallCooked[j ++] = 0;
	len = j;

	token = strtok(szCallCooked, "/");
	if (token == 0 || strlen(szCallCooked) == 0)
		return 0;

	token = strtok(0, "/");
	while (token != 0) {
		if (strlen(token) == 1) {
			char c = token[0];
			if (c >= 'a' && c <= 'z')
				c += 'A' - 'a';
			if (c >= 'A' && c <= 'Z' && (cSuffix == 0 || cSuffix == 'M' || cSuffix == 'P'))
				cSuffix = c;
		}
		token = strtok(0, "/");
	}

	return dxccdb_lookup_raw(pHeader, szCallCooked, cSuffix);
}
