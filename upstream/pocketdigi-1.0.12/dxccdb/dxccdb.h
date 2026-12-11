#pragma once

#ifdef __cplusplus
extern "C" {
#endif


typedef enum _Continent
{
	CONTINENT_INVALID = 0,
	CONTINENT_AF,
	CONTINENT_AN,
	CONTINENT_AS,
	CONTINENT_EU,
	CONTINENT_NA,
	CONTINENT_OC,
	CONTINENT_SA,
} Continent;

typedef struct _DXCCHeader
{
	// File starts with string table
	// Start of the master table
	int		m_nMasterTableStart;
	// Number of items of master table
	int		m_nMasterTableSize;
	// Start of the prefix table
	int		m_nPrefixTableStart;
	// Number of items of prefix table
	int		m_nPrefixTableSize;
	// Start of prefix table index
	int		m_nPrefixTableIndex;
} DXCCHeader;

typedef struct _DXCCItem
{
	// Data
	short	m_iDXCCPrefix;		// String index
	short	m_iDXCCSearch;		// String index
//	int		m_iDXCCMap;			// String index
//	char	m_iDXCCSort;		// 0..56
//	short	m_iCountryCode;		// 1..516
	short	m_iPrefixList;		// String index
	short	m_iDXCCName;		// String index
	short	m_iLocation;		// String index
	char	m_iContinent;		// AF, AN, AS, EU, NA, OC, SA
	char	m_iCQZone;			// 0..40 (0 - not assigned)
	char	m_iITUZone;			// 2..90 (0 - not assigned)
	char	m_iTimeZone;		// -14..11 (by 1/4) -64..64 (byte)
	short	m_iIOTA;			// continent + index AF1..49, AN1..16, AS2..76, EU1..175, NA5..146, OC2..200, SA2..36
	short	m_iLatitude;		// -90..81 * 128
	short	m_iLongitude;		// -179..179 * 128
	// int		m_iStartDate;
	// int		m_iEndDate;
} DXCCItem;

extern BOOL LocatorToLatitudeLongitude(LPCTSTR loc, float *fLat, float *fLon);
extern void CalculateBearingAndDistance(float fLat, float fLon, float fLat2, float fLon2, float *fDistance, float *fBearing);
extern LPCTSTR GetContinentString(Continent continent);

/// Find DXCC entry in the database. Return 0 if not found.
extern DXCCItem* dxccdb_lookup(const DXCCHeader *pHeader, LPCTSTR szCall);

#ifdef __cplusplus
} // extern "C"
#endif
