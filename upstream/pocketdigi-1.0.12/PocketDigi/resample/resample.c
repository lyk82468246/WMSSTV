/* resamplesubs.c - sampling rate conversion subroutines */
#include "resample.h"

#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <Windows.h>

#include "../misc/winsupport.h"
#include "../misc/fixedpoint.h"

#define IBUFFSIZE 4096                         /* Input buffer size */

#include "smallfilter.h"
#include "largefilter.h"
    
#include "filterkit.h"


#ifdef _DEBUG
static int pof = 0;             /* positive overflow count */
static int nof = 0;             /* negative overflow count */
#endif

_inline short WordToHword(int v, int scl)
{
    short out;
    int llsb = (1<<(scl-1));
    v += llsb;          /* round */
    v >>= scl;
    if (v>32767) {
#ifdef _DEBUG
        if (pof == 0)
          fprintf(stderr, "*** resample: sound sample overflow\n");
        else if ((pof % 10000) == 0)
          fprintf(stderr, "*** resample: another ten thousand overflows\n");
        pof++;
#endif
        v = 32767;
    } else if (v < -32768) {
#ifdef _DEBUG
        if (nof == 0)
          fprintf(stderr, "*** resample: sound sample (-) overflow\n");
        else if ((nof % 1000) == 0)
          fprintf(stderr, "*** resample: another thousand (-) overflows\n");
        nof++;
#endif
        v = -32768;
    }   
    out = (short) v;
    return out;
}

// Sampling rate up-conversion only subroutine
// Slightly faster than down-conversion
static int SrcUp(short X[], short Y[], double factor, UINT *Time, UINT dtb, UINT dhb,
                 int Nx,
	// parameters of the windowed SINC filter
	USHORT Nwing, USHORT LpScl, short Imp[], short ImpD[], BOOL Interp)
{
    short *Xp, *Ystart = Y;
    int	   v;
    UINT   endTime = *Time + (((int)Nx) << RESAMPLE_Np);
    
    while (*Time < endTime)
    {
        Xp = &X[*Time>>RESAMPLE_Np];     /* Ptr to current input sample */
//        Xp = X + ((*Time) >> RESAMPLE_Np);      /* Ptr to current input sample */
        // Perform left-wing inner product
        v =  FilterUp(Imp, ImpD, Nwing, Interp, Xp,     (short)(*Time&RESAMPLE_Pmask),              -1);
        // Perform right-wing inner product
        v += FilterUp(Imp, ImpD, Nwing, Interp, Xp + 1, (short)((((*Time)^RESAMPLE_Pmask)+1)&RESAMPLE_Pmask), 1);
        v >>= RESAMPLE_Nhg;              // Make guard bits
        v *= LpScl;             // Normalize for unity filter gain
        *Y++ = WordToHword(v,RESAMPLE_NLpScl); // strip guard bits, deposit output
        *Time += dtb;           // Move to next sample by time increment
    }
    return Y - Ystart; // Return the number of output samples
}

// Sampling rate conversion subroutine
static int SrcUD(short X[], short Y[], double factor, UINT *Time, UINT dtb, UINT dhb,
                 int Nx, USHORT Nwing, USHORT LpScl,
                 short Imp[], short ImpD[], BOOL Interp)
{
    short *Xp, *Ystart = Y;
    int	   v;
    UINT   endTime = *Time + (((int)Nx) << RESAMPLE_Np);

    while (*Time < endTime)
    {
        Xp = &X[*Time>>RESAMPLE_Np];     /* Ptr to current input sample */
        v = FilterUD(Imp, ImpD, Nwing, Interp, Xp, (short)(*Time&RESAMPLE_Pmask),
                     -1, dhb);  /* Perform left-wing inner product */
        v += FilterUD(Imp, ImpD, Nwing, Interp, Xp+1, 
		      /* previous (triggers warning): (short)((-*Time)&Pmask), */
                      (short)((((*Time)^RESAMPLE_Pmask)+1)&RESAMPLE_Pmask),
                      1, dhb);  /* Perform right-wing inner product */
        v >>= RESAMPLE_Nhg;              /* Make guard bits */
        v *= LpScl;             /* Normalize for unity filter gain */
        *Y++ = WordToHword(v,RESAMPLE_NLpScl);   /* strip guard bits, deposit output */
        *Time += dtb;           /* Move to next sample by time increment */
    }
    return Y - Ystart;        /* Return the number of output samples */
}

Resample* resample_new(int nBlockSizeIn, double factor, BOOL interpFilt, BOOL largeFilter)
{
	Resample *pThis = (Resample*)malloc(sizeof(Resample));
	if (pThis == 0)
		return 0;
	if (! resample_init(pThis, nBlockSizeIn, factor, interpFilt, largeFilter)) {
		resample_free(pThis);
		return 0;
	}
	return pThis;
}

void resample_free(Resample *pThis)
{
	if (pThis == 0)
		return;
	resample_destroy(pThis);
	free(pThis);
}

BOOL resample_init(Resample *pThis, int nBlockSizeIn, double factor, BOOL interpFilt, BOOL largeFilter)
{
	memset(pThis, 0, sizeof(Resample));
	pThis->factor		= factor;
	pThis->interpFilt	= interpFilt;
	pThis->largeFilter  = largeFilter;

    _ASSERT(RESAMPLE_Np < 16);
//    _ASSERT(RESAMPLE_Nb + RESAMPLE_Nhg + RESAMPLE_NLpScl < 32);
//    _ASSERT(RESAMPLE_Nh + RESAMPLE_Nb <= 32);

	if (largeFilter) {
        pThis->Nmult = LARGE_FILTER_NMULT;
        pThis->Imp   = LARGE_FILTER_IMP;   // Impulse response
        pThis->ImpD  = LARGE_FILTER_IMPD;  // Impulse response deltas
        pThis->LpScl = LARGE_FILTER_SCALE; // Unity-gain scale factor
        pThis->Nwing = LARGE_FILTER_NWING; // Filter table length
    } else {
        pThis->Nmult = SMALL_FILTER_NMULT;
        pThis->Imp   = SMALL_FILTER_IMP;   // Impulse response
        pThis->ImpD	 = SMALL_FILTER_IMPD;  // Impulse response deltas
        pThis->LpScl = SMALL_FILTER_SCALE; // Unity-gain scale factor
        pThis->Nwing = SMALL_FILTER_NWING; // Filter table length
    }

	// Attenuating resampler scale factor by 0.95 to reduce probability of clipping
    pThis->LpScl = (USHORT)((float)pThis->LpScl * 0.95f);

    // Account for increased filter gain when using factors less than 1
    if (factor < 1.0)
		pThis->LpScl = (USHORT)((double)pThis->LpScl * factor + 0.5);

    // Calc reach of LP filter wing & give some creeping room */
    pThis->Xoff				= (USHORT)(((pThis->Nmult + 1) / 2.0) * MAX(1.0, 1.0 / pThis->factor) + 10);
	pThis->nBlockSizeIn		= nBlockSizeIn + 2 * pThis->Xoff;
	pThis->nBlockSizeOut	= (int)((double)(nBlockSizeIn + pThis->Xoff) * pThis->factor + 2.0);

	pThis->pBlockIn			= (short*)malloc(sizeof(short) * pThis->nBlockSizeIn);
	pThis->pBlockOut		= (short*)malloc(sizeof(short) * pThis->nBlockSizeOut);

	// Output sampling period
    pThis->dtb = (UINT)((1.0 / factor) * (1 << RESAMPLE_Np) + 0.5);
    // Filter sampling period
    pThis->dhb = (UINT)(MIN(RESAMPLE_Npc, factor * RESAMPLE_Npc) * (1 << RESAMPLE_Na) + 0.5);

	if (pThis->pBlockIn == 0 || pThis->pBlockOut == 0) {
		resample_destroy(pThis);
		return FALSE;
	}

	resample_reset(pThis);
	pThis->pResampleFunction = (pThis->factor >= 1.0) ? // SrcUp() is faster if we can use it
		SrcUp : SrcUD;

	return TRUE;
}

void resample_destroy(Resample *pThis)
{
	free(pThis->pBlockIn);
	free(pThis->pBlockOut);
	memset(pThis, 0, sizeof(Resample));
}

void resample_reset(Resample *pThis)
{
	int i;

    pThis->Xp	 = pThis->Xoff;        // Current "now"-sample pointer for input
    pThis->Xread = pThis->Xoff;        // Position in input array to read into
    pThis->Time	 = pThis->Xoff << RESAMPLE_Np;  // Current-time pointer for converter

	// Need Xoff zeros at begining of sample
    for (i=0; i<pThis->Xoff; pThis->pBlockIn[i ++] = 0);
}

int resample_buffer(Resample *pThis, short *pDataIn, int nDataIn, short **pDataOut)
{
	int Nx, Nout, Ncreep;
	int nBufSize = pThis->Xread + nDataIn;
    int i;

	_ASSERT(nBufSize <= pThis->nBlockSizeIn);
	if (nBufSize > pThis->nBlockSizeIn)
		return -1;

    memcpy(pThis->pBlockIn + pThis->Xread, pDataIn, nDataIn << 1);

	Nx = nBufSize - 2 * pThis->Xoff; // number of samples processed
	if (Nx < 0) {
		*pDataOut = 0;
		pThis->Xread += nDataIn;
		return 0;
	}

    // Resample stuff in input buffer
    Nout = pThis->pResampleFunction(
		pThis->pBlockIn, pThis->pBlockOut, pThis->factor, &pThis->Time, pThis->dtb, pThis->dhb,
		Nx, pThis->Nwing, pThis->LpScl, pThis->Imp, pThis->ImpD, pThis->interpFilt);
    _ASSERT(Nout <= pThis->nBlockSizeOut);

    pThis->Time -= Nx << RESAMPLE_Np; // Move converter nDataIn samples back in time
    pThis->Xp	+= Nx;       // Advance by number of samples processed
    Ncreep = (pThis->Time >> RESAMPLE_Np) - pThis->Xoff; // Calc time accumulation in Time
    if (Ncreep) {
        pThis->Time -= Ncreep << RESAMPLE_Np; // Remove time accumulation
        pThis->Xp   += Ncreep;       // and add it to read pointer
    }
	// Copy part of input signal, that must be re-used
    for (i = 0; i < nBufSize - pThis->Xp + pThis->Xoff; ++ i)
        pThis->pBlockIn[i] = pThis->pBlockIn[i + pThis->Xp - pThis->Xoff]; 

	pThis->Xread = i;         // Pos in input buff to read new data into
    pThis->Xp	 = pThis->Xoff;
	*pDataOut	 = pThis->pBlockOut;
    return Nout;
}

extern int resample_flush(Resample *pThis, short **pDataOut)
{
	USHORT Nx, Nout;
	int nBufSize = pThis->Xread + pThis->Xoff;

	_ASSERT(nBufSize <= pThis->nBlockSizeIn);
	if (nBufSize > pThis->nBlockSizeIn)
		return -1;

    memset(pThis->pBlockIn + pThis->Xread, 0, pThis->Xoff << 1);

	Nx = nBufSize - 2 * pThis->Xoff; // number of samples processed
	if (Nx < 0) {
		*pDataOut = 0;
		resample_reset(pThis);
		return 0;
	}

    // Resample stuff in input buffer
    Nout = pThis->pResampleFunction(
		pThis->pBlockIn, pThis->pBlockOut, pThis->factor, &pThis->Time, pThis->dtb, pThis->dhb,
		Nx, pThis->Nwing, pThis->LpScl, pThis->Imp, pThis->ImpD, pThis->interpFilt);
    _ASSERT(Nout <= pThis->nBlockSizeOut);

	*pDataOut = pThis->pBlockOut;
	resample_reset(pThis);
    return Nout;
}
