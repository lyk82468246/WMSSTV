#ifndef __int_fft_h
#define __int_fft_h

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#include <windows.h>

extern BOOL fix_fft_initialize();
extern void fix_fft_destroy();

extern void window_hamming(short *fr, int n);
extern void window_hann(short *fr, int n);
extern int  fix_fft(short fr[], short fi[], int m, int inverse);
extern int  fix_rfft(short fr[], short fi[], int m);
extern void fix_loud(short loud[], short fr[], short fi[], int n, int scale_shift);
extern void fix_loud_kiss(short loud[], short fin[], int n, int scale_shift);

extern void sorensen_realfft_radix2(short *data, long n);

extern int db_from_ampl2(short re, short im);
extern int db_from_ampl2_2(UINT amp2);
extern double db_from_ampl2_test();

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __int_fft_h */
