#include <windows.h>
#include <stdio.h>
#include <tchar.h>

#include "../main/trx.h"
#include "../misc/winsupport.h"
#include "../resource.h"
#include "rsid.h"
#include "int_fft.h"
#include "fixedpoint.h"


UCHAR rsid_ids[] = {
	1, // BPSK31
	2, // BPSK63
//	3, // QPSK63
	4, // BPSK125

/*
	5, // QPSK125
	7, // PSKFEC31
	8, // PSK10
*/

/*
	9,  // MT63-500-LG
	10, // MT63-500-ST
	11, // MT63-500-VST
	12, // MT63-1000-LG
	13, // MT63-1000-ST
	14, // MT63-1000-VST
	15, // MT63-2000-LG
	17, // MT63-2000-ST
	18, // MT63-2000-VST
*/

/*
	19, // PSKAM10
	20, // PSKAM31
	21, // PSKAM50
*/
	22, // PSK63F
//	23, // PSK220F

/*
	24, // CHIP-64
	25, // CHIP-128
*/

	26, // CW
	27, // CCW-OOK-12
	28, // CCW-OOK-24
	29, // CCW-OOK-48
	30, // CCW-FSK-12
	31, // CCW-FSK-24
	33, // CCW-FSK-48

/*
	34, // PACTOR1-FEC
	35, // PACKET-300
	36, // PACKET-1200
	37, // ASCII-7
	38, // ASCII-8
*/

	39, // RTTY-45
	40, // RTTY-50
	41, // RTTY-75

//	42, // AMTOR FEC

	43, // THROB-1
	44, // THROB-2
	45, // THROB-4
	46, // THROBX-1
	47, // THROBX-2

	49, // CONTESTIA-8-250
	50, // CONTESTIA-16-500
	51, // CONTESTIA-32-1000
	52, // CONTESTIA-8-500
	53, // CONTESTIA-16-1000
	54, // CONTESTIA-4-500
	55, // CONTESTIA-4-250
//	56, // VOICE

	57, // MFSK16
//	60, // MFSK8

	61, // RTTYM-8-250
	62, // RTTYM-16-500
	63, // RTTYM-32-1000
	65, // RTTYM-8-500
	66, // RTTYM-16-1000
	67, // RTTYM-4-500
	68, // RTTYM-4-250
	
	69, // OLIVIA-8-250
	70, // OLIVIA-16-500
	71, // OLIVIA-32-1000
	72, // OLIVIA-8-500
	73, // OLIVIA-16-1000
	74, // OLIVIA-4-500
	75, // OLIVIA-4-250

/*
	76, // PAX
	77, // PAX2
	78, // DOMINOF
	79, // FAX
	81, // SSTV
*/

/*
	84, // DOMINOEX-4
	85, // DOMINOEX-5
	86, // DOMINOEX-8
	87, // DOMINOEX-11
	88, // DOMINOEX-16
	90, // DOMINOEX-22
	92, // DOMINOEX-4-FEC
	93, // DOMINOEX-5-FEC
	97, // DOMINOEX-8-FEC
	98, // DOMINOEX-11-FEC
	99, // DOMINOEX-16-FEC
	101, // DOMINOEX-22-FEC
*/

/*
	104, // FELD HELL
	105, // PSK HELL
	106, // HELL 80
	107, // FM HELL-105
	108, // FM HELL-245
	110, // QPSK31
	114, // 141A
	116, // OLIVIA-8-1000
	117, // CONTESTIA-8-1000
	119, // RTTYM-8-1000
	123, // DTMF
	125, // ALE400
	126, // BPSK250
	127, // QPSK250
	131, // FDMDV
	132, // JT65-A
	134, // JT65-B
	135, // JT65-C

	136, // THOR-4
	137, // THOR-8...137
	138, // THOR-16
	139, // THOR-5
	143, // THOR-11
	145, // THOR-22
	
	146, // THROBX 4bauds.

	147, // MFSK32
	148, // MFSK11
	152, // MFSK22
*/
};

#define RSID_NIDS (sizeof(rsid_ids) / sizeof(UCHAR))

RsId* rsid_new()
{
	RsId *pThis = (RsId*)malloc(sizeof(RsId));
	if (pThis == 0)
		return 0;
	if (! rsid_init(pThis)) {
		rsid_free(pThis);
		return 0;
	}
	return pThis;
}

void rsid_free(RsId *pThis)
{
	if (pThis == 0)
		return;
	rsid_destroy(pThis);
	free(pThis);
}

static void RsIdEncode(int code, UCHAR *rsid)
{
	int i, j;
	const int TABLEAU_CARRE[256] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15,
		0, 2, 4, 6, 8,10,12,14, 9,11,13,15, 1, 3, 5, 7,
		0, 3, 6, 5,12,15,10, 9, 1, 2, 7, 4,13,14,11, 8,
		0, 4, 8,12, 9,13, 1, 5,11,15, 3, 7, 2, 6,10,14,
		0, 5,10,15,13, 8, 7, 2, 3, 6, 9,12,14,11, 4, 1,
		0, 6,12,10, 1, 7,13,11, 2, 4,14, 8, 3, 5,15, 9,
		0, 7,14, 9, 5, 2,11,12,10,13, 4, 3,15, 8, 1, 6,
		0, 8, 9, 1,11, 3, 2,10,15, 7, 6,14, 4,12,13, 5,
		0, 9,11, 2,15, 6, 4,13, 7,14,12, 5, 8, 1, 3,10,
		0,10,13, 7, 3, 9,14, 4, 6,12,11, 1, 5,15, 8, 2,
		0,11,15, 4, 7,12, 8, 3,14, 5, 1,10, 9, 2, 6,13,
		0,12, 1,13, 2,14, 3,15, 4, 8, 5, 9, 6,10, 7,11,
		0,13, 3,14, 6,11, 5, 8,12, 1,15, 2,10, 7, 9, 4,
		0,14, 5,11,10, 4,15, 1,13, 3, 8, 6, 7, 9, 2,12,
		0,15, 7, 8,14, 1, 9, 6, 5,10, 2,13,11, 4,12, 3
	};

	const int indices[] = { 
		2, 4, 8, 9, 11, 15, 7, 14, 5, 10, 13, 3 
	};

	rsid[0] = code >> 8;
	rsid[1] = (code >> 4) & 0x0f;
	rsid[2] = code & 0x0f;
	for (i = 3; i < RSID_NSYMBOLS; ++ i)
		rsid[i] = 0;
	for (i = 0; i < 12; ++ i) {
		for (j = RSID_NSYMBOLS - 1; j > 0; -- j)
			rsid[j] = rsid[j - 1] ^ TABLEAU_CARRE[(rsid[j] << 4) + indices[i]];
		rsid[0] = TABLEAU_CARRE[(rsid[0] << 4) + indices[i]];
	}
}

BOOL rsid_init(RsId *pThis)
{
	int i;
	memset(pThis, 0, sizeof(RsId));
	// Initialize  of assigned mode/submode IDs.
	// It will be used for finding a code with lowest Hamming distance.
	// Fill hash tables
	memset(pThis->aHashTable1, 255, 256);
	memset(pThis->aHashTable2, 255, 256);
	pThis->pCodes = (UCHAR*)malloc(RSID_NIDS * RSID_NSYMBOLS);
	for (i = 0; i < RSID_NIDS; ++ i) {
		UCHAR *c = pThis->pCodes + i * RSID_NSYMBOLS;
		int    hash1;
		int    hash2;
		RsIdEncode(rsid_ids[i], c);
		hash1 = c[11] | (c[12] << 4);
		hash2 = c[13] | (c[14] << 4);
		// check whether there are clashes
		_ASSERT(pThis->aHashTable1[hash1] == 255);
		_ASSERT(pThis->aHashTable2[hash2] == 255);
		pThis->aHashTable1[hash1] = i;
		pThis->aHashTable2[hash2] = i;
	}
	// Infinity, no good pattern received
	pThis->iPrevDistance = 100;
	return TRUE;
}

void rsid_destroy(RsId *pThis)
{
	free(pThis->pCodes);
	pThis->pCodes = 0;
}

static int HammingDistance(RsId *pThis, int iBucket, UCHAR *p2)
{
	int dist = 0;
	int i;
	int j = pThis->iTime - RSID_NTIMES + 1; // first value
	if (j < 0)
		j += RSID_NTIMES;
	for (i = 0; i < RSID_NSYMBOLS; ++ i) {
		if (pThis->aBuckets[j][iBucket] != *p2 ++)
			if (++ dist == 2)
				return dist;
		j += 2;
		if (j >= RSID_NTIMES)
			j -= RSID_NTIMES;
	}
	return dist;
}

static int HammingDistance2(const UCHAR *p1, UCHAR *p2, int nLen)
{
	int dist = 0;
	int i;
	for (i = 0; i < RSID_NSYMBOLS; ++ i) {
		if (p1[i] != p2[i])
			if (++ dist == 2)
				return dist;
	}
	return dist;
}

static void CalculateBuckets(RsId *pThis, const int *pSpectrum, int iBegin, int iEnd)
{
	int   iAmp, iAmpMax;
	int   iBucketMax = iBegin - 2;
	int   i, j, jEnd;

	for (i = iBegin; i < iEnd; i += 2) {
		if (iBucketMax == i - 2) {
			// The maximum amplitude is out of span. Sweep over all the 16 coefficients
			iAmpMax		= pSpectrum[i];
			iBucketMax	= i;
			jEnd		= i + 32;
			for (j = i + 2; j < jEnd; j += 2) {
				iAmp = pSpectrum[j];
				if (iAmp > iAmpMax) {
					iAmpMax    = iAmp;
					iBucketMax = j;
				}
			}
		} else {
			j    = i + 30;
			iAmp = pSpectrum[j];
			if (iAmp > iAmpMax) {
				iAmpMax    = iAmp;
				iBucketMax = j;
			}
		}
		_ASSERT(pThis->iTime >= 0 && pThis->iTime < RSID_NTIMES);
		_ASSERT(i >= 0 && i < RSID_NBUCKETS);
		pThis->aBuckets[pThis->iTime][i] = (iBucketMax - i) >> 1;
	}
}

#if 1
BOOL rsid_search_amp(
	RsId *pThis,
	const int *pSpectrum,
	int *pSymbolOut,
	int *pBinOut,
	int *pDistanceOut,
	int *pMetricsOut)
{
	int i, j;
	int iDistanceMin = 99;  // infinity
	int iDistance;
	int iBin		 = -1;
	int iSymbol		 = -1;
	int iEnd		 = pThis->nBinHigh - 30;
	int i1, i2, i3;

	_ASSERT(pThis->iTime >= 0 && pThis->iTime < RSID_NTIMES);
	if (++ pThis->iTime == RSID_NTIMES)
		pThis->iTime = 0;

	i1 = pThis->iTime - 6;
	i2 = i1 + 2;
	i3 = i2 + 2;

	if (i1 < 0) {
		i1 += RSID_NTIMES;
		if (i2 < 0) {
			i2 += RSID_NTIMES;
			if (i3 < 0)
				i3 += RSID_NTIMES;
		}
	}

	_ASSERT(pThis->nBinLow  >= 0 && pThis->nBinLow < 1024);
	_ASSERT(pThis->nBinHigh >= 0 && pThis->nBinHigh < 1024);
	CalculateBuckets(pThis, pSpectrum, pThis->nBinLow,     pThis->nBinHigh - 30);
	CalculateBuckets(pThis, pSpectrum, pThis->nBinLow + 1, pThis->nBinHigh - 30);

	for (i = pThis->nBinLow; i < iEnd; ++ i) {
		j = pThis->aHashTable1[pThis->aBuckets[i1][i] | (pThis->aBuckets[i2][i] << 4)];
		if (j != 255) {
			iDistance = HammingDistance(pThis, i, pThis->pCodes + j * RSID_NSYMBOLS);
			if (iDistance < 2 && iDistance < iDistanceMin) {
				iDistanceMin = iDistance;
				iSymbol  	 = rsid_ids[j];
				iBin		 = i;
			}
		}
		j = pThis->aHashTable2[pThis->aBuckets[i3][i] | (pThis->aBuckets[pThis->iTime][i] << 4)];
		if (j != 255) {
			iDistance = HammingDistance(pThis, i, pThis->pCodes + j * RSID_NSYMBOLS);
			if (iDistance < 2 && iDistance < iDistanceMin) {
				iDistanceMin = iDistance;
				iSymbol		 = rsid_ids[j];
				iBin		 = i;
			}
		}
	}

	if (iSymbol == -1) {
		// No RSID found in this time slice.
		// If there is a code stored from the previous time slice, return it.
		if (pThis->bPrevTimeSliceValid) {
			*pSymbolOut		= pThis->iPrevSymbol;
			*pBinOut		= pThis->iPrevBin;
			*pDistanceOut	= pThis->iPrevDistance;
			*pMetricsOut	= 0;
			pThis->bPrevTimeSliceValid = FALSE;
			return TRUE;
		}
		return FALSE;
	}

	if (! pThis->bPrevTimeSliceValid || 
		iDistanceMin <= pThis->iPrevDistance) {
		pThis->iPrevSymbol		= iSymbol;
		pThis->iPrevBin			= iBin;
		pThis->iPrevDistance	= iDistanceMin;
	}
	pThis->bPrevTimeSliceValid = TRUE;
	return FALSE;
}
#endif

#if 0
BOOL rsid_search_amp(
	RsId *pThis, 
	const int *pSpectrum,
	int *pSymbolOut,
	int *pBinOut,
	int *pDistanceOut,
	int *pMetricsOut)
{
	int i, j;
	int iDistanceMin = 99;  // infinity
#ifdef RSID_CALCULATE_METRICS
	int iMetricsMax	 = -1;
#endif /* RSID_CALCULATE_METRICS */
	int iBin		 = -1;
	int iSymbol		 = -1;
	UCHAR c[RSID_NSYMBOLS]; // current received RSID symbol

	for (i = pThis->nBinLow; i + 15 * 2 <= pThis->nBinHigh; ++ i) {
		int iBucketMax = -1;
		int iAmpMax    = -1;
#ifdef RSID_CALCULATE_METRICS
		int iAmpSum	   = 0;
#endif /* RSID_CALCULATE_METRICS */
		int iDistance	= 99999; // infinity
		int iSymbolThis = 0;
#ifdef RSID_CALCULATE_METRICS
		int iMetrics	= 0;
#endif /* RSID_CALCULATE_METRICS */

		for (j = 0; j < 2 * RSID_NSYMBOLS - 2; ++ j) {
			pThis->aBuckets[j][i] = pThis->aBuckets[j + 1][i];
#ifdef RSID_CALCULATE_METRICS
			pThis->aMetrics[j][i] = pThis->aMetrics[j + 1][i];
#endif /* RSID_CALCULATE_METRICS */
		}
		for (j = 0; j < 16; ++ j) {
			int iAmp = pSpectrum[i + (j << 1)];
#ifdef RSID_CALCULATE_METRICS
			iAmpSum += iAmp;
#endif /* RSID_CALCULATE_METRICS */
			if (iAmp > iAmpMax) {
				iAmpMax = iAmp;
				iBucketMax = j;
			}
		}
		pThis->aBuckets[2 * RSID_NSYMBOLS - 2][i] = iBucketMax;
#ifdef RSID_CALCULATE_METRICS
		pThis->aMetrics[2 * RSID_NSYMBOLS - 2][i] = (iAmpSum == 0) ? 0 : (iAmpMax * 10000 / iAmpSum);
#endif /* RSID_CALCULATE_METRICS */

		for (j = 0; j < RSID_NSYMBOLS; ++ j) {
			c[j]      = pThis->aBuckets[j << 1][i];
#ifdef RSID_CALCULATE_METRICS
			iMetrics += pThis->aMetrics[j << 1][i];
#endif /* RSID_CALCULATE_METRICS */
		}
		j = pThis->aHashTable1[c[11] | (c[12] << 4)];
		if (j != 255) {
			int iDistance2 = HammingDistance2(c, pThis->pCodes + j * RSID_NSYMBOLS, RSID_NSYMBOLS);
			if (iDistance2 < iDistance) {
				iDistance	= iDistance2;
				iSymbolThis	= rsid_ids[j];
			}
		}
		j = pThis->aHashTable2[c[13] | (c[14] << 4)];
		if (j != 255) {
			int iDistance2 = HammingDistance2(c, pThis->pCodes + j * RSID_NSYMBOLS, RSID_NSYMBOLS);
			if (iDistance2 < iDistance) {
				iDistance	= iDistance2;
				iSymbolThis	= rsid_ids[j];
			}
		}

		if (iDistance <= 1 && // one error
			(iDistance < iDistanceMin
#ifdef RSID_CALCULATE_METRICS
			|| (iDistance == iDistanceMin && iMetrics > iMetricsMax)
#endif /* RSID_CALCULATE_METRICS */
			)) {
			iDistanceMin = iDistance;
#ifdef RSID_CALCULATE_METRICS
			iMetricsMax	 = iMetrics;
#endif /* RSID_CALCULATE_METRICS */
			iBin		 = i;
			iSymbol		 = iSymbolThis;
		}
	}

	if (iSymbol == -1) {
		// No RSID found in this time slice.
		// If there is a code stored from the previous time slice, return it.
		if (pThis->bPrevTimeSliceValid) {
			*pSymbolOut		= pThis->iPrevSymbol;
			*pBinOut		= pThis->iPrevBin;
			*pDistanceOut	= pThis->iPrevDistance;
#ifdef RSID_CALCULATE_METRICS
			*pMetricsOut	= pThis->iPrevMetrics;
#else /* RSID_CALCULATE_METRICS */
			*pMetricsOut	= 0;
#endif /* RSID_CALCULATE_METRICS */
			pThis->bPrevTimeSliceValid = FALSE;
			return TRUE;
		}
		return FALSE;
	}

	if (! pThis->bPrevTimeSliceValid || 
#ifdef RSID_CALCULATE_METRICS
		iDistanceMin < pThis->iPrevDistance || (iDistanceMin == pThis->iPrevDistance && iMetricsMax >= pThis->iPrevMetrics)) {
#else /* RSID_CALCULATE_METRICS */
		iDistanceMin <= pThis->iPrevDistance) {
#endif /* RSID_CALCULATE_METRICS */
		pThis->iPrevSymbol		= iSymbol;
		pThis->iPrevBin			= iBin;
		pThis->iPrevDistance	= iDistanceMin;
#ifdef RSID_CALCULATE_METRICS
		pThis->iPrevMetrics		= iMetricsMax;
#endif /* RSID_CALCULATE_METRICS */
	}
	pThis->bPrevTimeSliceValid = TRUE;
	return FALSE;
}
#endif

BOOL rsid_search(
	RsId *pThis, 
	const short *pSamples, int nSamples, BOOL bReverse,
	int *pSymbolOut,
	int *pBinOut,
	int *pDistanceOut,
	int *pMetricsOut)
{
	int i;
	// make backup of search boundaries
	int	nBinLow  = pThis->nBinLow;
	int	nBinHigh = pThis->nBinHigh;

	if (bReverse) {
		pThis->nBinLow  = 1024 - nBinHigh;
		pThis->nBinHigh = 1024 - nBinLow;
	}

	for (;;) {
		int nSamplesToCopy = 1024 - pThis->nInputSamples;
		int iReal, iImag;
		if (nSamplesToCopy > nSamples)
			nSamplesToCopy = nSamples;
		memcpy(pThis->aInputSamples + pThis->nInputSamples, pSamples, nSamplesToCopy * sizeof(short));
		pThis->nInputSamples += nSamplesToCopy;
		nSamples -= nSamplesToCopy;
		pSamples += nSamplesToCopy;
		if (pThis->nInputSamples != 1024) {
			if (bReverse) {
				pThis->nBinLow  = nBinLow;
				pThis->nBinHigh = nBinHigh;
			}
			return FALSE;
		}
		memcpy(pThis->aFFTReal, pThis->aInputSamples, 1024 * sizeof(short));
		memset(pThis->aFFTReal + 1024, 0, 1024 * sizeof(short));

		sorensen_realfft_radix2(pThis->aFFTReal, 2048);
		*pThis->aFFTAmpl = 0;
		if (bReverse) {
			for (i = 1; i < 1024; ++ i) {
				iReal = pThis->aFFTReal[1024 - i];
				iImag = pThis->aFFTReal[1024 + i];
#ifdef RSID_CALCULATE_METRICS
				pThis->aFFTAmpl[i] = isqrt(iReal * iReal + iImag * iImag);
#else /* RSID_CALCULATE_METRICS */
				pThis->aFFTAmpl[i] = iReal * iReal + iImag * iImag;
#endif /* RSID_CALCULATE_METRICS */
			}
		} else {
			for (i = 1; i < 1024; ++ i) {
				iReal = pThis->aFFTReal[i];
				iImag = pThis->aFFTReal[2048 - i];
#ifdef RSID_CALCULATE_METRICS
				pThis->aFFTAmpl[i] = isqrt(iReal * iReal + iImag * iImag);
#else /* RSID_CALCULATE_METRICS */
				pThis->aFFTAmpl[i] = iReal * iReal + iImag * iImag;
#endif /* RSID_CALCULATE_METRICS */
			}
		}

		if (rsid_search_amp(pThis, pThis->aFFTAmpl, pSymbolOut, pBinOut, pDistanceOut, pMetricsOut)) {
			pThis->nInputSamples = 0;
			if (bReverse) {
				*pBinOut = 1024 - *pBinOut - 31;
				pThis->nBinLow  = nBinLow;
				pThis->nBinHigh = nBinHigh;
			}
			rsid_apply(pThis, *pSymbolOut, *pBinOut);
			return TRUE;
		}
		memcpy(pThis->aInputSamples, pThis->aInputSamples + 512, 512 * sizeof(short));
		pThis->nInputSamples = 512;
	}
}

extern void RsIdSetModeSubmodeFreq(trx_mode_t nModeNew, int nSubmodeNew, int iFreqNew);

void rsid_apply(RsId *pThis, int iSymbol, int iBin)
{
	int freq = (int)((double)(iBin << 4) * 11025.0 / 2048.0 + 0.5 + 1291.99);
	trx_mode_t mode;
	int submode = 0;

	switch (iSymbol) {
	case 1:	 mode = MODE_PSK; submode = ID_SUBMODE_PSK_BPSK31;	break;
	case 2:  mode = MODE_PSK; submode = ID_SUBMODE_PSK_BPSK63;	break;
	case 4:  mode = MODE_PSK; submode = ID_SUBMODE_PSK_BPSK125;	break;
	case 22: mode = MODE_PSK; submode = ID_SUBMODE_PSK_PSK63F;	break;

	case 26:
	case 27:
	case 28:
	case 29:
	case 30:
	case 31:
	case 33: mode = MODE_CW; break;

//	37, // ASCII-7
//	38, // ASCII-8

	case 39: mode = MODE_RTTY; submode = ID_SUBMODE_RTTY_HAM_45_170; break;

	case 43: mode = MODE_THROB; submode = ID_SUBMODE_TPS1;	break;
	case 44: mode = MODE_THROB; submode = ID_SUBMODE_TPS2;	break;
	case 45: mode = MODE_THROB; submode = ID_SUBMODE_TPS4;	break;

	case 46: mode = MODE_THROBX; submode = ID_SUBMODE_TPS1;	break;
	case 47: mode = MODE_THROBX; submode = ID_SUBMODE_TPS2;	break;

	case 49: mode = MODE_CONTESTIA; submode = ID_SUBMODE_8_250;	break;
	case 50: mode = MODE_CONTESTIA; submode = ID_SUBMODE_16_500; break;
	case 51: mode = MODE_CONTESTIA; submode = ID_SUBMODE_32_1K;	break;
	case 52: mode = MODE_CONTESTIA; submode = ID_SUBMODE_8_500;	break;
	case 53: mode = MODE_CONTESTIA; submode = ID_SUBMODE_16_1K;	break;
	case 54: mode = MODE_CONTESTIA; submode = ID_SUBMODE_4_500;	break;
	case 55: mode = MODE_CONTESTIA; submode = ID_SUBMODE_4_250;	break;
	case 57: mode = MODE_MFSK16; break;

	case 61: mode = MODE_RTTYM; submode = ID_SUBMODE_8_250;		break;
	case 62: mode = MODE_RTTYM; submode = ID_SUBMODE_16_500;	break;
	case 63: mode = MODE_RTTYM; submode = ID_SUBMODE_32_1K;		break;
	case 65: mode = MODE_RTTYM; submode = ID_SUBMODE_8_500;		break;
	case 66: mode = MODE_RTTYM; submode = ID_SUBMODE_16_1K;		break;
	case 67: mode = MODE_RTTYM; submode = ID_SUBMODE_4_500;		break;
	case 68: mode = MODE_RTTYM; submode = ID_SUBMODE_4_250;		break;
	
	case 69: mode = MODE_OLIVIA; submode = ID_SUBMODE_8_250;	break;
	case 70: mode = MODE_OLIVIA; submode = ID_SUBMODE_16_500;	break;
	case 71: mode = MODE_OLIVIA; submode = ID_SUBMODE_32_1K;	break;
	case 72: mode = MODE_OLIVIA; submode = ID_SUBMODE_8_500;	break;
	case 73: mode = MODE_OLIVIA; submode = ID_SUBMODE_16_1K;	break;
	case 74: mode = MODE_OLIVIA; submode = ID_SUBMODE_4_500;	break;
	case 75: mode = MODE_OLIVIA; submode = ID_SUBMODE_4_250;	break;

	case 110: mode = MODE_PSK; submode = ID_SUBMODE_PSK_QPSK31; break;

	default: _ASSERT(FALSE);
	}

	RsIdSetModeSubmodeFreq(mode, submode, freq);
}

BOOL rsid_encode(trx_mode_t mode, int submode, UCHAR *rsid)
{
	int code = 0;
	switch (mode) {
	case MODE_PSK:
		switch (submode)
		{
		case ID_SUBMODE_PSK_BPSK31:		code = 1; break;
		case ID_SUBMODE_PSK_BPSK63:		code = 2; break;
		case ID_SUBMODE_PSK_BPSK125:	code = 4; break;
		case ID_SUBMODE_PSK_PSK63F:		code = 22; break;
		case ID_SUBMODE_PSK_QPSK31:		code = 110; break;
		}
		break;
	case MODE_CW:
		code = 26;
		break;
	case MODE_RTTY:
		switch (submode) {
		case ID_SUBMODE_RTTY_HAM_45_170: code = 39; break;
		}
		break;
	case MODE_THROB:
		switch (submode) {
		case ID_SUBMODE_TPS1:	code = 43;	break;
		case ID_SUBMODE_TPS2:	code = 44;	break;
		case ID_SUBMODE_TPS4:	code = 45;	break;
		}
		break;
	case MODE_THROBX:
		switch (submode) {
		case ID_SUBMODE_TPS1:	code = 46;	break;
		case ID_SUBMODE_TPS2:	code = 47;	break;
		}
		break;
	case MODE_CONTESTIA:
		switch (submode) {
		case ID_SUBMODE_8_250:	code = 49;	break;
		case ID_SUBMODE_16_500:	code = 50;	break;
		case ID_SUBMODE_32_1K:	code = 51;	break;
		case ID_SUBMODE_8_500:	code = 52;	break;
		case ID_SUBMODE_16_1K:	code = 53;	break;
		case ID_SUBMODE_4_500:	code = 54;	break;
		case ID_SUBMODE_4_250:	code = 55;	break;
		}
		break;
	case MODE_MFSK16:
		code = 57;
		break;
	case MODE_RTTYM:
		switch (submode) {
		case ID_SUBMODE_8_250:	code = 61;	break;
		case ID_SUBMODE_16_500:	code = 62;	break;
		case ID_SUBMODE_32_1K:	code = 63;	break;
		case ID_SUBMODE_8_500:	code = 65;	break;
		case ID_SUBMODE_16_1K:	code = 66;	break;
		case ID_SUBMODE_4_500:	code = 67;	break;
		case ID_SUBMODE_4_250:	code = 68;	break;
		}
		break;
	case MODE_OLIVIA:
		switch (submode) {
		case ID_SUBMODE_8_250:	code = 69;	break;
		case ID_SUBMODE_16_500:	code = 70;	break;
		case ID_SUBMODE_32_1K:	code = 71;	break;
		case ID_SUBMODE_8_500:	code = 72;	break;
		case ID_SUBMODE_16_1K:	code = 73;	break;
		case ID_SUBMODE_4_500:	code = 74;	break;
		case ID_SUBMODE_4_250:	code = 75;	break;
		}
		break;
	}

	if (code == 0)
		return FALSE;
	RsIdEncode(code, rsid);
	return TRUE;
}
