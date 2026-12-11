#include <Windows.h>
#include <math.h>
#include <iostream>
#include <tchar.h>
#include <crtdbg.h>
#include <map>
#include <string>
#include <vector>
#include <algorithm>
#include "dxccdb.h"

class CStringEntry
{
public:
	CStringEntry(const char* value, int idx) : m_strValue(value), m_iIndex(idx), m_iSuffixOf(-1), m_iSuffixIndex(-1) {}
	CStringEntry(const CStringEntry &entry) : 
		m_strValue(entry.m_strValue), m_iIndex(entry.m_iIndex), 
		m_iSuffixOf(entry.m_iSuffixOf), m_iSuffixIndex(entry.m_iSuffixIndex) {}
	CStringEntry& operator=(const CStringEntry &entry) {
		m_strValue		= entry.m_strValue;
		m_iIndex		= entry.m_iIndex;
		m_iSuffixOf		= entry.m_iSuffixOf;
		m_iSuffixIndex	= entry.m_iSuffixIndex;
		return *this;
	}
	std::string		m_strValue;
	int				m_iIndex;
	int				m_iSuffixOf;
	int				m_iSuffixIndex;
};

class CDXCCPrefix
{
public:
	CDXCCPrefix() : m_iPrefix(-1), m_iIndex(-1) {}
	CDXCCPrefix(const CDXCCPrefix &prefix) : 
		m_strPrefix(prefix.m_strPrefix), 
		m_iPrefix(prefix.m_iPrefix), 
		m_iIndex(prefix.m_iIndex) {}
	CDXCCPrefix& operator=(const CDXCCPrefix &prefix) {
		m_strPrefix = prefix.m_strPrefix;
		m_iPrefix	= prefix.m_iPrefix;
		m_iIndex	= prefix.m_iIndex;
		return *this;
	}
	std::string		m_strPrefix;
	int				m_iPrefix;
	int				m_iIndex;
};

static std::vector<CStringEntry>			s_aStrings;
static std::map<std::string, int>			s_mapStrings;
static std::vector<CDXCCPrefix>				s_aPrefixes;
static std::vector<DXCCItem>				s_aMaster;
static std::vector<int>						s_aMasterIndex;

static std::vector<char>					s_aResult;

static int NewString(const char *szString)
{
	_ASSERT(szString[0] >= 0);
	if (szString == 0 || szString[0] == 0)
		return -1;
	std::map<std::string, int>::iterator it = s_mapStrings.find(szString);
	if (it != s_mapStrings.end())
		return it->second;
	int idx = (int)s_aStrings.size();
	s_aStrings.push_back(CStringEntry(szString, idx));
	s_mapStrings[szString] = idx;
	return idx;
}

const char* GetString(const void *pData, int idx)
{
	if (idx == 0)
		return "";
	return (char*)pData + idx;
}

static void AddString(int iValue)
{
	int idx = (int)s_aResult.size();
	s_aResult.push_back(0);
	s_aResult.push_back(0);
	if (iValue == -1) {
		*(short*)&s_aResult[idx] = 0;
	} else {
		if (s_aStrings[iValue].m_iSuffixOf == -1)
			*(short*)&s_aResult[idx] = s_aStrings[iValue].m_iIndex;
		else
			*(short*)&s_aResult[idx] = s_aStrings[s_aStrings[iValue].m_iSuffixOf].m_iIndex + s_aStrings[iValue].m_iSuffixIndex;
		const char *ptr1 = GetString((void*)&s_aResult.front(), *(short*)&s_aResult[idx]);
		const char *ptr2 = s_aStrings[iValue].m_strValue.c_str();
		_ASSERT(strcmp(ptr1, ptr2) == 0);
	}
}

static void AddInt(int iValue)
{
	int idx = (int)s_aResult.size();
	s_aResult.push_back(0);
	s_aResult.push_back(0);
	s_aResult.push_back(0);
	s_aResult.push_back(0);
	*(int*)&s_aResult[idx] = iValue;
}

static void AddShort(int iValue)
{
	int idx = (int)s_aResult.size();
	s_aResult.push_back(0);
	s_aResult.push_back(0);
	*(short*)&s_aResult[idx] = iValue;
}

static void AddUnsignedShort(int iValue)
{
	int idx = (int)s_aResult.size();
	s_aResult.push_back(0);
	s_aResult.push_back(0);
	*(unsigned short*)&s_aResult[idx] = iValue;
}

Continent ToContinent(const char *name)
{
	if (strcmp(name, "AF") == 0)
		return CONTINENT_AF;
	if (strcmp(name, "AN") == 0)
		return CONTINENT_AN;
	if (strcmp(name, "AS") == 0)
		return CONTINENT_AS;
	if (strcmp(name, "EU") == 0)
		return CONTINENT_EU;
	if (strcmp(name, "NA") == 0)
		return CONTINENT_NA;
	if (strcmp(name, "OC") == 0)
		return CONTINENT_OC;
	if (strcmp(name, "SA") == 0)
		return CONTINENT_SA;
	return CONTINENT_INVALID;
}

bool LowerPrefix(const CDXCCPrefix &p1, const CDXCCPrefix &p2)
{
	char		strPrefix1[80];
	char		strPrefix2[80];
	const char *szPrefix1 = (p1.m_iPrefix == -1) ? 0 : s_aStrings[p1.m_iPrefix].m_strValue.c_str();
	const char *szPrefix2 = (p2.m_iPrefix == -1) ? 0 : s_aStrings[p2.m_iPrefix].m_strValue.c_str();
	strcpy(strPrefix1, p1.m_strPrefix.c_str());
	strcpy(strPrefix2, p2.m_strPrefix.c_str());
	strPrefix1[2] = 0;
	strPrefix2[2] = 0;
	if (szPrefix1 != 0)
		strcat(strPrefix1, szPrefix1);
	if (szPrefix2 != 0)
		strcat(strPrefix2, szPrefix2);
	return strcmp(strPrefix1, strPrefix2) == -1;
}

static bool LoadPrefixTable()
{
	FILE *pFile = ::fopen("prefix.txt", "rt");
	char  buf[4096];
	// skip headers
	fgets(buf, 4096, pFile);
	while (! feof(pFile) && fgets(buf, 4096, pFile) != 0) {
		char *ptr = buf;
		char *aTokens[4];
		int   nTokens = 0;
		aTokens[nTokens ++] = ptr;
		while (*ptr != 0 && nTokens < 4) {
			if (*ptr == '\t') {
				*ptr ++ = 0;
				aTokens[nTokens ++] = ptr;
			} else
				++ ptr;
		}
		if (nTokens == 4 && aTokens[2][0] != '~') { // not deleted
			char *szLast = aTokens[3];
			while (strlen(szLast) > 0 && 
				(szLast[strlen(szLast) - 1] == '\r' || szLast[strlen(szLast) - 1] == '\n'))
				szLast[strlen(szLast) - 1] = 0;			
			CDXCCPrefix item;
			item.m_strPrefix = aTokens[2];
			int len = (int)strlen(aTokens[2]);
			if (len >= 4 && aTokens[2][len - 2] == '-') {
				_ASSERT(aTokens[2][len - 1] >= 'A' && aTokens[2][len - 1] <= 'Z');
				aTokens[2][1]  = aTokens[2][len - 1] - 'A' + 'a';
				aTokens[2][len - 2] = 0;
				item.m_iPrefix = NewString(aTokens[2] + 1);
			} else
				item.m_iPrefix = (aTokens[2][1] == 0) ? -1 : NewString(aTokens[2] + 2);
			item.m_iIndex = atoi(aTokens[3]) - 1;
			s_aPrefixes.push_back(item);
		}
	}
	std::sort(s_aPrefixes.begin(), s_aPrefixes.end(), LowerPrefix);
	return true;
}

static void TrimLeadingSpaces(char *szString)
{
	int i = 0;
	int len = (int)strlen(szString);
	while (i < len && (szString[i] == ' ' || szString[i] == '\t'))
		++ i;
	if (i > 0)
		memmove(szString, szString + i, len - i + 1);
}

static void TrimTrailingSpaces(char *szString)
{
	int i = (int)strlen(szString) - 1;
	while (i >= 0 && (szString[i] == ' ' || szString[i] == '\t'))
		szString[i --] = 0;
}

static void TrimSpaces(char *szString)
{
	TrimLeadingSpaces(szString);
	TrimTrailingSpaces(szString);
}

static bool LoadMasterTable()
{
	FILE *pFile = ::fopen("master.txt", "rt");
	char  buf[4096];
	int   i;
	// skip headers
	fgets(buf, 4096, pFile);
	while (! feof(pFile) && fgets(buf, 4096, pFile) != 0) {
		char *ptr = buf;
		char *aTokens[17];
		int   nTokens = 0;
		aTokens[nTokens ++] = ptr;
		while (*ptr != 0 && nTokens < 17) {
			if (*ptr == '\t') {
				*ptr ++ = 0;
				aTokens[nTokens ++] = ptr;
			} else
				++ ptr;
		}
		char *szLast = aTokens[16];
		while (strlen(szLast) > 0 && 
			(szLast[strlen(szLast) - 1] == '\r' || szLast[strlen(szLast) - 1] == '\n'))
			szLast[strlen(szLast) - 1] = 0;
		for (i = 0; i < nTokens; ++ i)
			TrimSpaces(aTokens[i]);
		if (nTokens == 17 && aTokens[5][0] != '~') { // not deleted
			DXCCItem item;
			item.m_iDXCCPrefix	= NewString(aTokens[0]);
			item.m_iDXCCSearch	= NewString(aTokens[1]);
//			item.m_iDXCCMap		= NewString(aTokens[2]);
//			item.m_iDXCCSort	= NewString(aTokens[3]);
//			item.m_iCountryCode = atoi(aTokens[4]);
			item.m_iPrefixList	= NewString(aTokens[5]);
			item.m_iDXCCName	= NewString(aTokens[6]);
			item.m_iLocation	= NewString(aTokens[7]);
			item.m_iContinent	= ToContinent(aTokens[8]);
			item.m_iCQZone		= atoi(aTokens[9]);
			item.m_iITUZone		= atoi(aTokens[10]);
			item.m_iTimeZone    = (char)(atof(aTokens[12]) * 4.0);
			if (strlen(aTokens[11]) < 6)
				item.m_iIOTA	= 0;
			else {
				aTokens[11][2]  = 0;
				item.m_iIOTA	= (ToContinent(aTokens[11]) << 8) + atoi(aTokens[11] + 3);
			}
			item.m_iLatitude  = (short)floor(atof(aTokens[13]) * 128.0f + 0.5f);
			item.m_iLongitude = (short)floor(atof(aTokens[14]) * 128.0f + 0.5f);
			s_aMasterIndex.push_back((int)s_aMaster.size());
			s_aMaster.push_back(item);
		} else
			s_aMasterIndex.push_back(-1);
	}
	return true;
}

static void AddPrefix(int idx, const char *szPrefix)
{
	_ASSERT(strlen(szPrefix) < 10);
	CDXCCPrefix item;
	item.m_strPrefix = szPrefix;
	int len = (int)strlen(szPrefix);
	if (len >= 4 && szPrefix[len - 2] == '-') {
		char szPrefixCopy[80];
		strcpy(szPrefixCopy, szPrefix);
		_ASSERT(szPrefix[len - 1] >= 'A' && szPrefix[len - 1] <= 'Z');
		szPrefixCopy[1]  = szPrefix[len - 1] - 'A' + 'a';
		szPrefixCopy[len - 2] = 0;
		item.m_iPrefix = NewString(szPrefixCopy + 1);
	} else
		item.m_iPrefix = (szPrefix[1] == 0) ? -1 : NewString(szPrefix + 2);
	item.m_iIndex = idx;
	s_aPrefixes.push_back(item);
}

static int LowerThanChar(const void *c1, const void *c2)
{
	if (*((const char*)c1) < *((const char*)c2))
		return -1;
	if (*((const char*)c1) == *((const char*)c2))
		return 0;
	return 1;
}

static bool AddPrefixes(int idxMaster, const char *pBegin, const char *pEnd)
{
	char		szPrefix[80];
	char		szMask[80];
	int			nMaskChars = 0;
	int			nMaskIdx   = -1;
	bool		bInv = false;
	const char *c   = pBegin;
	int			idx = 0;
	char		ic;

	if (pBegin == pEnd)
		return false;

	while (c != pEnd) {
		if (*c == '[') {
			if (nMaskIdx != -1)
				// Only one wildcard allowed in the mask
				return false;
			if (*c == '!') {
				bInv = true;
				++ c;
			}
			for (;;) {
				char c1 = *c ++;
				if ((c1 < 'A' || c1 > 'Z') && (c1 < 'a' || c1 > 'z') && (c1 < '0' || c1 > '9'))
					return false;
				if (*c ++ != '-')
					return false;
				char c2 = *c ++;
				if ((c2 < 'A' || c2 > 'Z') && (c2 < 'a' || c2 > 'z') && (c2 < '0' || c2 > '9'))
					return false;
				if (c1 >= 'a' && c1 <= 'z')
					c1 += 'A' - 'a';
				if (c2 >= 'a' && c2 <= 'z')
					c2 += 'A' - 'a';
				if (c1 > c2)
					return false;
				for (ic = c1; ic <= c2; ++ ic)
					szMask[nMaskChars ++] = ic;
				if (*c == ']')
					break;
				if (*c != ';')
					return false;
				++ c;
				if (nMaskChars > 50)
					return false;
			}
			nMaskIdx = idx;
			szPrefix[idx ++] = *c ++;
		} else if (*c == '#') {
			// expands to the numbers 0 through 9, generating 10 prefix-to-Entity associations
			for (ic = '0'; ic <= '9'; ++ ic)
				szMask[nMaskChars ++] = ic;
			nMaskIdx = idx;
			szPrefix[idx ++] = *c ++;
		} else if (*c == '?') {
			// expands to the letters A through Z, generating 26 prefix-to-Entity associations
			for (ic = 'A'; ic <= 'Z'; ++ ic)
				szMask[nMaskChars ++] = ic;
			nMaskIdx = idx;
			szPrefix[idx ++] = *c ++;
		} else if (*c == '$') {
			// expands to the letters A through G, I through K, and M through Z, 
			// generating 24 prefix-to-Entity associations 
			// (used in defining US prefixes for the 0, 6, 7, 8, and 9 call areas)
			for (ic = 'A'; ic <= 'G'; ++ ic)
				szMask[nMaskChars ++] = ic;
			for (ic = 'I'; ic <= 'K'; ++ ic)
				szMask[nMaskChars ++] = ic;
			for (ic = 'M'; ic <= 'Z'; ++ ic)
				szMask[nMaskChars ++] = ic;
			nMaskIdx = idx;
			szPrefix[idx ++] = *c ++;
		} else if (*c == '%') {
			// expands to the letters A through G, I through K, M through N, and Q through Z, 
			// generating 23 prefix-to-Entity associations 
			// (used in defining US prefixes for the 1, 2, 3, 4, and 5 call areas)
			for (ic = 'A'; ic <= 'G'; ++ ic)
				szMask[nMaskChars ++] = ic;
			for (ic = 'I'; ic <= 'K'; ++ ic)
				szMask[nMaskChars ++] = ic;
			for (ic = 'M'; ic <= 'N'; ++ ic)
				szMask[nMaskChars ++] = ic;
			for (ic = 'Q'; ic <= 'Z'; ++ ic)
				szMask[nMaskChars ++] = ic;
			nMaskIdx = idx;
			szPrefix[idx ++] = *c ++;
		} else if (*c == '&') {
			// expands to the letters A through G and I though K, 
			// generating 10 prefix-to-Entity associations (used in defining US AA prefixes)
			for (ic = 'A'; ic <= 'G'; ++ ic)
				szMask[nMaskChars ++] = ic;
			for (ic = 'I'; ic < 'K'; ++ ic)
				szMask[nMaskChars ++] = ic;
			nMaskIdx = idx;
			szPrefix[idx ++] = *c ++;
		} else if (*c == '!') {
			// expands to the letters A through I, generating 9 prefix-to-Entity associations 
			// (used in defining the U prefixes assigned to European Russia)
			for (ic = 'A'; ic <= 'I'; ++ ic)
				szMask[nMaskChars ++] = ic;
			nMaskIdx = idx;
			szPrefix[idx ++] = *c ++;
		} else if ((*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || (*c == '-')) {
			szPrefix[idx ++] = *c ++;
		} else if (*c >= 'a' && *c <= 'z') {
			szPrefix[idx ++] = (*c ++) - 'a' + 'A';
		} else if (*c == ' ')
			++ c; // ignore spaces
		else
			return false;
	}

	szPrefix[idx] = 0;
	if (nMaskIdx == -1) {
		AddPrefix(idxMaster, szPrefix);
		return true;
	}

	if (nMaskChars == 0)
		return false;

	// Sort and remove duplicates
	::qsort(szMask, nMaskChars, 1, LowerThanChar);
	int nMaskChars2 = 1;
	int i;
	for (i = 1; i < nMaskChars; ++ i)
		if (szMask[nMaskChars2 - 1] != szMask[i])
			szMask[nMaskChars2 ++] = szMask[i];
	nMaskChars = nMaskChars2;

	if (bInv) {
		szMask[nMaskChars] = 0;
		char *c2 = szMask;
		for (char c = 'A'; c <= 'Z'; ++ c) {
			if (*c2 == 0 || c < *c2) {
				szPrefix[nMaskIdx] = c;
				AddPrefix(idxMaster, szPrefix);
			}
			if (c == *c2)
				++ c2;
		}
	} else {
		for (i = 0; i < nMaskChars; ++ i) {
			szPrefix[nMaskIdx] = szMask[i];
			AddPrefix(idxMaster, szPrefix);
		}
	}

	return true;
}

void RecalculatePrefixTable()
{
	s_aPrefixes.clear();
	s_aMasterIndex.clear();

	for (UINT i = 0; i < s_aMaster.size(); ++ i) {
		LPCSTR szToken = s_aStrings[s_aMaster[i].m_iPrefixList].m_strValue.c_str();
		if (*szToken == 0)
			continue;
		LPCSTR szEnd   = strchr(szToken, ',');
		while (szEnd != 0) {
			AddPrefixes(i, szToken, szEnd);
			szToken = szEnd + 1;
			szEnd   = strchr(szToken, ',');
		}
		AddPrefixes(i, szToken, szToken + strlen(szToken));
		s_aMasterIndex.push_back(i);
	}

	std::sort(s_aPrefixes.begin(), s_aPrefixes.end(), LowerPrefix);
}

bool SortByStringLengthLowerThan(const CStringEntry &e1, const CStringEntry &e2)
{
	if (e1.m_strValue.length() > e2.m_strValue.length())
		return true;
	if (e1.m_strValue.length() < e2.m_strValue.length())
		return false;
	return e1.m_strValue < e2.m_strValue;
}

static void CompressStrings()
{
	std::vector<CStringEntry> aStrings = s_aStrings;
	std::sort(aStrings.begin(), aStrings.end(), SortByStringLengthLowerThan);

	// Reverse strings
	for (int i = 0; i < (int)aStrings.size(); ++ i)
		std::reverse(aStrings[i].m_strValue.begin(), aStrings[i].m_strValue.end());

	int nReduced = 0;
	for (int i = (int)aStrings.size() - 1; i > 0; -- i) {
		for (int j = 0; j < i; ++ j) {
			if (strncmp(aStrings[i].m_strValue.c_str(), aStrings[j].m_strValue.c_str(), aStrings[i].m_strValue.length()) == 0) {
				CStringEntry &entry = s_aStrings[aStrings[i].m_iIndex];
				entry.m_iSuffixOf	 = aStrings[j].m_iIndex;
				entry.m_iSuffixIndex = (int)(aStrings[j].m_strValue.length() - aStrings[i].m_strValue.length());
				++ nReduced;
				break;
			}
		}
	}
}

static void SerializeStringTable()
{
	for (unsigned i = 0; i < s_aStrings.size(); ++ i) {
		if (s_aStrings[i].m_iSuffixOf != -1)
			continue;
		s_aStrings[i].m_iIndex = (int)s_aResult.size();
		for (int j = 0; j < (int)s_aStrings[i].m_strValue.length(); ++ j)
			s_aResult.push_back(s_aStrings[i].m_strValue[j]);
		s_aResult.push_back(0);
	}
}

static void SerializeMasterTable()
{
	// Pad to 4 bytes and store start of prefix table.
	while ((s_aResult.size() & 0x03) != 0)
		s_aResult.push_back(0);
	// Store pointer to the start of master table
	((int*)&s_aResult.front())[0] = (int)s_aResult.size();
	// Store length of master table
	((int*)&s_aResult.front())[1] = (int)s_aMaster.size();
	// Store master table.
	for (int i = 0; i < (int)s_aMaster.size(); ++ i) {
		AddString(s_aMaster[i].m_iDXCCPrefix);		// String index
		AddString(s_aMaster[i].m_iDXCCSearch);		// String index
//		m_iDXCCMap;			// String index
//		m_iDXCCSort;		// 0..56
//		m_iCountryCode;		// 1..516
		AddString(s_aMaster[i].m_iPrefixList);		// String index
		AddString(s_aMaster[i].m_iDXCCName);			// String index
		AddString(s_aMaster[i].m_iLocation);			// String index
		s_aResult.push_back(s_aMaster[i].m_iContinent);
		s_aResult.push_back(s_aMaster[i].m_iCQZone);
		s_aResult.push_back(s_aMaster[i].m_iITUZone);
		s_aResult.push_back(s_aMaster[i].m_iTimeZone);
		AddShort(s_aMaster[i].m_iIOTA);
		AddShort(s_aMaster[i].m_iLatitude);
		AddShort(s_aMaster[i].m_iLongitude);
//		AddShort(s_aMaster[i].m_iStartDate);
//		AddShort(s_aMaster[i].m_iEndDate);
	}
}

static void SerializePrefixTable()
{
	// Pad to 4 bytes and store start of prefix table.
	while ((s_aResult.size() & 0x03) != 0)
		s_aResult.push_back(0);
	// Store pointer to the start of prefix table.
	((int*)&s_aResult.front())[2] = (int)s_aResult.size();
	// Store length of prefix table.
	((int*)&s_aResult.front())[3] = (int)s_aPrefixes.size();
	// Store prefix table.
	for (int i = 0; i < (int)s_aPrefixes.size(); ++ i) {
		AddString(s_aPrefixes[i].m_iPrefix);
		const char *ptr  = GetString(&s_aResult.front(), *((short*)&s_aResult[s_aResult.size() - 2]));
		const char *ptr2 = s_aPrefixes[i].m_strPrefix.c_str();
		_ASSERT(s_aPrefixes[i].m_iIndex >= 0 && s_aPrefixes[i].m_iIndex < (int)s_aMasterIndex.size());
		int idx = s_aMasterIndex[s_aPrefixes[i].m_iIndex];
		_ASSERT(idx >= 0 && idx < (int)s_aMaster.size());
		AddUnsignedShort(idx);
	}
}

static void SerializePrefixIndex()
{
	// Pad to 4 bytes and store start of prefix table.
	while ((s_aResult.size() & 0x03) != 0)
		s_aResult.push_back(0);
	// Store pointer to the start of prefix index.
	((int*)&s_aResult.front())[4] = (int)s_aResult.size();
	// Store prefix index.
	int iStart = (int)s_aResult.size();
	for (int i = 0; i < 36 * 37; ++ i)
		AddShort(0);
	short *pIndex = (short*)&s_aResult[iStart];
	int iPrefix = 0;
	for (int i = 0; i < 36; ++ i) {
		char c1 = (i < 10) ? (i + '0') : (i - 10 + 'A');
		for (int j = 0; j < 37; ++ j) {
			char c2 = (j == 0) ? 0 : ((j < 11) ? (j + '0' - 1) : (j - 11 + 'A'));
			while (iPrefix < (int)s_aPrefixes.size() && s_aPrefixes[iPrefix].m_strPrefix[0] == c1 && s_aPrefixes[iPrefix].m_strPrefix[1] == c2)
				++ iPrefix;
			*pIndex ++ = iPrefix;
		}
	}
}

static void ExportToCSource(const char *path)
{
	FILE *pFile = ::fopen(path, "wt");
	int   i     = 0;
	int   len   = (int)s_aResult.size();
	while (i < len) {
		int column = 5;
		fprintf(pFile, "\t\"");
		while (column < 74 && i < len) {
			unsigned char c = *(unsigned char*)&s_aResult[i ++];
			if (c >= ' ' && c <= '~' && c != '"' && c != '\\') {
				fprintf(pFile, "%c", c);
				column += 1;
			} else {
				fprintf(pFile, "\\%03o", c);
				column += 4;
			}
		}
		fprintf(pFile, "\"\n");
	}
	fclose(pFile);
}

static void ExportToBinary(const char *path)
{
	FILE *pFile = ::fopen(path, "wb");
	::fwrite(&s_aResult.front(), s_aResult.size(), 1, pFile);
	::fclose(pFile);
}

int _tmain(int argc, _TCHAR* argv[])
{
//	LoadPrefixTable();
	LoadMasterTable();
	RecalculatePrefixTable();
	CompressStrings();

	AddInt(0);	// Leave space for master table start pointer.
	AddInt(0);	// Leave space for master table size.
	AddInt(0);	// Leave space for prefix table start pointer.
	AddInt(0);	// Leave space for prefix table size.

	SerializeStringTable();
	SerializeMasterTable();
	SerializePrefixTable();
	SerializePrefixIndex();

	// Pad to 4 bytes and store start of prefix table.
	while ((s_aResult.size() & 0x03) != 0)
		s_aResult.push_back(0);

//	ExportToCSource("..\\PocketDigi\\dxccdata.inl");
	ExportToBinary("..\\PocketDigi\\res\\dxccdata.bin");

	return 0;
}
