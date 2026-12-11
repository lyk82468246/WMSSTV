/*
 *    viterbi.h  --  Viterbi decoder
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

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------- */

#define PATHMEM 64

typedef struct viterbi Viterbi;

struct viterbi {
	int traceback;
	int chunksize;
	int nstates;

	int *output;

	int *metrics[PATHMEM];
	int *history[PATHMEM];

	int sequence[PATHMEM];

	int mettab[2][256];

	unsigned int ptr;
};

extern Viterbi*	viterbi_init(int k, int poly1, int poly2);

extern int		viterbi_set_traceback(Viterbi *v, int traceback);
extern int		viterbi_set_chunksize(Viterbi *v, int chunksize);
extern int		viterbi_decode(Viterbi *v, unsigned char *sym, int *metric);
extern void		viterbi_reset(Viterbi *v);
extern void		viterbi_free(Viterbi *v);

/* ---------------------------------------------------------------------- */

struct encoder {
	int *output;
	unsigned int shreg;
	unsigned int shregmask;
};

extern struct encoder  *encoder_init(int k, int poly1, int poly2);
extern void				encoder_reset(struct encoder *e);
extern void				encoder_free(struct encoder *e);
extern int				encoder_encode(struct encoder *e, int bit);

/* ---------------------------------------------------------------------- */

#ifdef __cplusplus
} // extern "C"
#endif