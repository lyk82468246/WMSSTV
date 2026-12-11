/*
 *    sfft.h  --  Sliding FFT
 *
 *    Copyright (C) 2001, 2002, 2003
 *      Tomi Manninen (oh2bns@sral.fi)
 *
 *    This file is part of gMFSK.
 *
 *    gMFSK is free software; you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation; either version 2 of the License, or
 *    (at your option) any later version.
 *
 *    gMFSK is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with gMFSK; if not, write to the Free Software
 *    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */

#ifndef _SFFT_H
#define _SFFT_H

typedef struct _dblcomplex dblcomplex;
struct _dblcomplex {
	double re;
	double im;
};

struct sfft {
	int fftlen;
	int first;
	int last;
	int ptr;
	dblcomplex *twiddles;
	dblcomplex *bins;
	dblcomplex *history;
	double corr;
};

extern struct sfft *sfft_init(int, int, int);
extern void sfft_free(struct sfft *);

extern dblcomplex *sfft_run(struct sfft *, dblcomplex);

#endif
