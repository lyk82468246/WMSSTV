
/* 
Tone separation: 10.766Hz
Integer tone separator (x 16): 172
Error on 16 tones: 0.25Hz

Tone duration: 0.093 sec
Tone duration, #samples at 8ksps: 743
Error on 15 tones: negligible


1024 samples -> 512 tones
2048 samples, second half zeros

each 512 samples new FFT
*/

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <Windows.h>

#define RSID_NSYMBOLS   15
#define RSID_NBUCKETS	1024
#define RSID_NTIMES		(RSID_NSYMBOLS * 2 - 1)

enum {
	RSID_BANDWIDTH_500 = 0,
	RSID_BANDWIDTH_1K,
	RSID_BANDWIDTH_WIDE,
};

// #define RSID_CALCULATE_METRICS

typedef struct _RsId RsId;

struct _RsId {
	// Table of precalculated Reed Solomon symbols
	UCHAR  *pCodes;

	// Span of FFT bins, in which the RSID will be searched for
	int		nBinLow;
	int		nBinHigh;

	// Decoder state
	short	aInputSamples[1024];
	int		nInputSamples;
	short   aFFTReal[2048];
	UINT	aFFTAmpl[1024];

	// Hashing tables
	UCHAR	aHashTable1[256];
	UCHAR	aHashTable2[256];

	BOOL	bPrevTimeSliceValid;
	int		iPrevDistance;
#ifdef RSID_CALCULATE_METRICS
	int		iPrevMetrics;
#endif /* RSID_CALCULATE_METRICS */
	int		iPrevBin;
	int		iPrevSymbol;
	int		iTime; // modulo RSID_NTIMES
	UCHAR	aBuckets[RSID_NTIMES][RSID_NBUCKETS];
#ifdef RSID_CALCULATE_METRICS
	int		aMetrics[RSID_NTIMES][RSID_NBUCKETS];
#endif /* RSID_CALCULATE_METRICS */
};

extern RsId*	rsid_new();
extern void		rsid_free(RsId *pThis);
extern BOOL		rsid_init(RsId *rsid);
extern void		rsid_destroy(RsId *rsid);

extern BOOL		rsid_encode(trx_mode_t mode, int submode, UCHAR *rsid);
extern BOOL		rsid_search(RsId *rsid, const short *pSamples, int nSamples, BOOL bReverse, 
							int *pSymbolOut, int *pBinOut, int *pDistanceOut, int *pMetricsOut);
extern void		rsid_apply(RsId *pThis, int iSymbol, int iBin);

#ifdef __cplusplus
} // extern "C"
#endif
