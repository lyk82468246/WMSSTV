
#include "../misc/winsupport.h"
#include <math.h>
#include "int_fft.h"

/*      fix_fft.c - Fixed-point Fast Fourier Transform  */
/*
        fix_fft()       perform FFT or inverse FFT
        window()        applies a Hanning window to the (time) input
        fix_loud()      calculates the loudness of the signal, for
                        each freq point. Result is an integer array,
                        units are dB (values will be negative).
        FIX_MPY()       perform fixed-point multiplication.
        Sinewave[1024]  sinewave normalized to 32767 (= 1.0).
        Low_pass        Low-pass filter, cutoff at sample_freq / 4.


        All data are fixed-point short integers, in which
        -32768 to +32768 represent -1.0 to +1.0. Integer arithmetic
        is used for speed, instead of the more natural floating-point.

        For the forward FFT (time -> freq), fixed scaling is
        performed to prevent arithmetic overflow, and to map a 0dB
        sine/cosine wave (i.e. amplitude = 32767) to two -6dB freq
        coefficients; the one in the lower half is reported as 0dB
        by fix_loud(). The return value is always 0.

        For the inverse FFT (freq -> time), fixed scaling cannot be
        done, as two 0dB coefficients would sum to a peak amplitude of
        64K, overflowing the 32k range of the fixed-point integers.
        Thus, the fix_fft() routine performs variable scaling, and
        returns a value which is the number of bits LEFT by which
        the output must be shifted to get the actual amplitude
        (i.e. if fix_fft() returns 3, each value of fr[] and fi[]
        must be multiplied by 8 (2**3) for proper scaling.
        Clearly, this cannot be done within the fixed-point short
        integers. In practice, if the result is to be used as a
        filter, the scale_shift can usually be ignored, as the
        result will be approximately correctly normalized as is.


        TURBO C, any memory model; uses inline assembly for speed
        and for carefully-scaled arithmetic.

        Written by:  Tom Roberts  11/8/89
        Made portable:  Malcolm Slaney 12/15/94 malcolm@interval.com

                Timing on a Macintosh PowerBook 180.... (using Symantec C6.0)
                        fix_fft (1024 points)             8 ticks
                        fft (1024 points - Using SANE)  112 Ticks
                        fft (1024 points - Using FPU)    11

*/

#define FIX_MPY(A,B)    ((short)(((long)(A) * (long)(B))>>15))

#define N_WAVE          (4 * 1024)  /* dimension of Sinewave[] */
#define LOG2_N_WAVE     12          /* log2(N_WAVE) */
#ifndef fixed
#define fixed short
#endif

fixed *Sinewave = NULL;
int db_from_ampl(fixed re, fixed im);

BOOL fix_fft_initialize()
{
	int    i;
	double dValueMax = 32767;
	int    iValueMax = 32767;

	Sinewave = (fixed*)malloc(N_WAVE * sizeof(fixed));
	if (Sinewave == 0)
		return FALSE;

	for (i = 0; i < (N_WAVE >> 1); ++ i) {
		double dValue = dValueMax * sin(6.283185307179586476925286766559 * (double)i / (double)N_WAVE);
		int    iValue = (int)(dValue + 0.5);
		if (iValue > iValueMax)
			iValue = iValueMax;
		Sinewave[i] = iValue;
	}
	for (; i < N_WAVE; ++ i)
		Sinewave[i] = - Sinewave[i - (N_WAVE >> 1)];

	return TRUE;
}

void fix_fft_destroy()
{
	free(Sinewave);
	Sinewave = NULL;
}

/*
    fix_fft() - perform fast Fourier transform.

    if n>0 FFT is done, if n<0 inverse FFT is done
    fr[n],fi[n] are real,imaginary arrays, INPUT AND RESULT.
    size of data = 2**m
    set inverse to 0=dft, 1=idft
*/
int fix_fft(fixed fr[], fixed fi[], int m, int inverse)
{
	int mr,nn,i,j,l,k,istep, n, scale, shift;
	fixed qr,qi,tr,ti,wr,wi;

	n = 1<<m;

	if(n > N_WAVE)
		return -1;

	mr = 0;
	nn = n - 1;
	scale = 0;

	/* decimation in time - re-order data */
	for(m=1; m<=nn; ++m) {
		l = n;
		do {
			l >>= 1;
		} while(mr+l > nn);
		mr = (mr & (l-1)) + l;

		if(mr <= m) 
			continue;
		tr = fr[m];
		fr[m] = fr[mr];
		fr[mr] = tr;
		ti = fi[m];
		fi[m] = fi[mr];
		fi[mr] = ti;
	}

    l = 1;
    k = LOG2_N_WAVE-1;
    while(l < n) {
		if(inverse) {
			/* variable scaling, depending upon data */
			shift = 0;
			for(i=0; i<n; ++i) {
				j = fr[i];
				if(j < 0)
					j = -j;
				m = fi[i];
				if(m < 0)
					m = -m;
				if(j > 16383 || m > 16383) {
					shift = 1;
					break;
				}
			}
			if(shift)
				++scale;
		} else {
			/* fixed scaling, for proper normalization -
				there will be log2(n) passes, so this
				results in an overall factor of 1/n,
				distributed to maximize arithmetic accuracy. */
			shift = 1;
		}
		/* it may not be obvious, but the shift will be performed
			on each data point exactly once, during this pass. */
		istep = l << 1;
		for(m=0; m<l; ++m) {
			j = m << k;
			/* 0 <= j < N_WAVE/2 */
			_ASSERT(j >= 0);
			_ASSERT(j < N_WAVE/2);
			wr =  Sinewave[j+N_WAVE/4];
			wi = -Sinewave[j];
			if(inverse)
				wi = -wi;
			if(shift) {
				wr >>= 1;
				wi >>= 1;
			}
			for(i=m; i<n; i+=istep) {
				j = i + l;
				tr = FIX_MPY(wr,fr[j]) - FIX_MPY(wi,fi[j]);
				ti = FIX_MPY(wr,fi[j]) + FIX_MPY(wi,fr[j]);
				qr = fr[i];
				qi = fi[i];
				if (shift) {
					qr >>= 1;
					qi >>= 1;
				}
				fr[j] = qr - tr;
				fi[j] = qi - ti;
				fr[i] = qr + tr;
				fi[i] = qi + ti;
			}
		}
		--k;
		l = istep;
    }

    return scale;
}

/////////////////////////////////////////////////////////
// Sorensen in-place radix-2 FFT for real values
// data: array of doubles:
// re(0),re(1),re(2),...,re(size-1)
// 
// output:
// re(0),re(1),re(2),...,re(size/2),im(size/2-1),...,im(1)
// normalized by array length
//
// Source: 
// Sorensen et al: Real-Valued Fast Fourier Transform Algorithms,
// IEEE Trans. ASSP, ASSP-35, No. 6, June 1987

void sorensen_realfft_radix2(short *data,long n)
{
	int		a, e;
	int     xt, t1, t2, cc, ss;
	long	i, j, k, n1, n2, n3, n4, i1, i2, i3, i4;

	n4=n-1;
  
	// data shuffling
	for (i=0,j=0,n2=n/2; i<n4 ; i++) {
		if (i<j) {
			xt=data[j];
			data[j]=data[i];
			data[i]=xt;
		}
		k = n2;
		while (k<=j) {
			j-=k;
			k>>=1;	
		}
		j+=k;
	}
	
	// First level butterflies
#if 1
	for (i = 0; i < n; i += 2) {
		xt			= data[i];
		data[i]		= (xt + data[i+1]) >> 1;
		data[i+1]	= (xt - data[i+1]) >> 1;
	}

    n2 = 1;
    for (k = n; k > 2; k >>= 1) {
#else
	for (i = 0; i < n; i += 4) {
		t1 = data[i    ] + data[i + 1];
		t2 = data[i + 2] + data[i + 3];
		data[i + 1] = (data[i    ] - data[i + 1]) >> 2;
		data[i + 3] = (data[i + 2] - data[i + 3]) >> 2;
		data[i    ] = (t1 + t2) >> 2;
		data[i + 2] = (t1 - t2) >> 2;
	}

	n2 = 2;
	for (k = n; k > 4; k >>= 1) {
#endif

		n4 = n2;
		n2 = n4 << 1;
		n1 = n2 << 1;
		e = N_WAVE / n1;
		for (i = 0; i < n; i += n1) {
			xt = data[i];
			data[i]			= (xt + data[i+n2]) >> 1;
			data[i+n2]		= (xt - data[i+n2]) >> 1;
			data[i+n4+n2]	= - data[i+n4+n2];
			a = e;
			n3=n4-1;
			for (j = 1; j <=n3; j++){
				i1 = i + j;
				i2 = i - j + n2;
				i3 = i1 + n2;
				i4 = i - j + n1;
				cc = Sinewave[N_WAVE/4 + a];
				ss = Sinewave[a];
				a += e;
				t1 = (data[i3] * cc + data[i4] * ss) >> 15;
				t2 = (data[i3] * ss - data[i4] * cc) >> 15;
				data[i4] = (  data[i2] - t2) >> 1;
				data[i3] = (- data[i2] - t2) >> 1;
				data[i2] = (  data[i1] - t1) >> 1;
				data[i1] = (  data[i1] + t1) >> 1;
			}
		}
	}
}

// Hann window
void window_hann(fixed *fr, int n)
{
    int i, j, k;

    j = N_WAVE / n;
    n >>= 1;
	for(i = 0, k = N_WAVE / 4; i < n; ++ i, k += j)
		fr[i] = FIX_MPY(fr[i], 16384 - (Sinewave[k] >> 1));
    n <<= 1;
	for(k -= j; i < n; ++ i, k -= j)
        fr[i] = FIX_MPY(fr[i], 16384 - (Sinewave[k] >> 1));
}

void window_hamming(fixed *fr, int n)
{
    int i, j, k;

    j = N_WAVE / n;
    n >>= 1;
	for(i = 0, k = N_WAVE / 4; i < n; ++ i, k += j)
		fr[i] = FIX_MPY(fr[i], (1156119296 - 30254 * Sinewave[k]) >> 16);
    n <<= 1;
	for(k -= j; i < n; ++ i, k -= j)
		fr[i] = FIX_MPY(fr[i], (1156119296 - 30254 * Sinewave[k]) >> 16);
}

// decibel table << 16 from 1/2 to 1
static int aDbTable[64] = {
	-197283,
	-192870,
	-188525,
	-184245,
	-180028,
	-175873,
	-171778,
	-167740,
	-163760,
	-159834,
	-155961,
	-152141,
	-148371,
	-144651,
	-140978,
	-137352,
	-133772,
	-130236,
	-126744,
	-123294,
	-119885,
	-116517,
	-113188,
	-109898,
	-106645,
	-103429,
	-100249,
	-97104,
	-93993,
	-90916,
	-87872,
	-84860,
	-81880,
	-78930,
	-76011,
	-73122,
	-70261,
	-67429,
	-64625,
	-61848,
	-59098,
	-56375,
	-53677,
	-51004,
	-48357,
	-45733,
	-43134,
	-40558,
	-38006,
	-35476,
	-32968,
	-30482,
	-28018,
	-25575,
	-23153,
	-20751,
	-18369,
	-16007,
	-13664,
	-11341,
	-9036,
	-6750,
	-4482,
	-2232
};

int db_from_ampl2(fixed re, fixed im)
{
	// compute square amplitude of the input signal
	UINT amp2     = re * re + im * im;
	int  exponent;
	int  res;

	if (amp2 == 0)
		return 0;

	//FIXME
//	return (int)(10.0 * 65536.0 * log10(re * re + im * im) + 0.5);

	// normalize amp2
	// exponent needs 5 bits (0..30)
	exponent = 31;
	amp2 <<= 1;
	while (exponent && !(amp2 & 0x80000000)) {
		-- exponent; 
		amp2 <<= 1;
	}
	res = exponent * 197283;

	// LOG(N)=LOG(M * 2^E)=LOG(M) + E*LOG(2)

	// search mantisa in the lookup table
	res += aDbTable[(amp2&0x7FFFFFFF)>>(31 - 6)];
	return res;
}

int db_from_ampl2_2(UINT amp2)
{
	// compute square amplitude of the input signal
	int  exponent;
	int  res;

	if (amp2 == 0)
		return 0;

	// normalize amp2
	// exponent needs 5 bits (0..30)
	if (amp2 & 0x0ffff0000) {
		if (amp2 & 0x0ff000000) {
			exponent = 31;
			amp2   <<= 1;
		} else {
			exponent = 23;
			amp2   <<= 9;
		}
	} else {
		if (amp2 & 0x0ff00) {
			exponent = 15;
			amp2   <<= 17;
		} else {
			exponent = 7;
			amp2   <<= 25;
		}
	}

	while (exponent && !(amp2 & 0x80000000)) {
		-- exponent;
		amp2 <<= 1;
	}
	res = exponent * 197283;

	// LOG(N)=LOG(M * 2^E)=LOG(M) + E*LOG(2)

	// search mantisa in the lookup table
	res += aDbTable[(amp2 & 0x7FFFFFFF) >> (31 - 6)];
	return res;
}

double db_from_ampl2_test()
{
	double diffMax = 0.0;
	int    i, j;

	for (i = 100; i < 32767; ++ i) {
		for (j = 100; j < 32767; j += 100) {
			double db1 = (double)db_from_ampl2(i, j);
			double db2 = 10.0 * 65536.0 * log10(i * i + j * j);
			double diff = fabs(db2 - db1);
			if (diff > diffMax)
				diffMax = diff;
		}
	}

	return diffMax;
}

