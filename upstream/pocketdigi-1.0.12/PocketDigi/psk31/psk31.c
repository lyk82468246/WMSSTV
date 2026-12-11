/*
 *    psk31.c  --  PSK31 modem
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

#include "psk31.h"
#include "../misc/winsupport.h"
#include "../misc/fixedpoint.h"
#include "../misc/filter.h"
#include "../misc/mixer.h"
#include "../main/sndmodem.h"
#include "../main/trxctrl.h"
#include "../resource.h"
#include "coeff.h"

#define	QPSK_K		5
#define	QPSK_POLY1	0x17
#define	QPSK_POLY2	0x19

#define	PSKF_K		7
#define	PSKF_POLY1	0x6d
#define	PSKF_POLY2	0x4f

static void psk31_txinit(Trx *trx)
{
	Psk31 *s = (Psk31*)trx->modem;

	s->phaseacc = 0;

	c_re(s->prevsymbol) = 1;
	c_im(s->prevsymbol) = 0;

	s->preamble = s->dcdbits;
	s->shreg	= 0;

	if (s->enc != 0)
		encoder_reset(s->enc);

	if (g_TrxCtrl.nType == TRXCTRL_ATS3_BELL202 || g_TrxCtrl.nType == TRXCTRL_ATS3_MANCHESTER)
		trxctrl_ats3_start_bpsk(&g_TrxCtrl, trx->pModem, trx->nTxFrequency);
}

static void psk31_rxinit(Trx *trx)
{
	Psk31 *s = (Psk31*)trx->modem;

	s->phaseacc = 0;

	c_re(s->prevsymbol) = MAXINT;
	c_im(s->prevsymbol) = 0;

	c_re(s->quality) = 0;
	c_im(s->quality) = 0;

	s->shreg = 0;
	s->dcdshreg = 0;
	s->dcd = 0;

	s->bitclk = 0;

	// PSKF63/125, viterbi voting
	s->symcounter	= 0;
	s->met1			= 0;
	s->met2			= 0;

	if (s->dec1)
		viterbi_reset(s->dec1);
	if (s->dec2)
		viterbi_reset(s->dec2);
}

static void psk31_free(Psk31 *s)
{
	if (s) {
		filter_free(s->fir1);
		filter_free(s->fir2);

		encoder_free(s->enc);
		viterbi_free(s->dec1);
		viterbi_free(s->dec2);

		free(s->txshape);
		free(s->txshape2);

		free(s);
	}
}

static void psk31_destructor(Trx *trx)
{
	Psk31 *s = (Psk31*)trx->modem;

	psk31_free(s);

	trx->modem = NULL;
	trx->txinit = NULL;
	trx->rxinit = NULL;
	trx->txprocess = NULL;
	trx->rxprocess = NULL;
	trx->destructor = NULL;
}

void psk31_init(Trx *trx)
{
	Psk31 *s;
	int i;

	if ((s = calloc(1, sizeof(Psk31))) == NULL)
		return;

	s->qpsk = FALSE;
	s->fec  = FALSE;

	switch (trx->submode) {
	case ID_SUBMODE_PSK_BPSK31:
	default:
		s->symbollen = 256;
		trx->submode = ID_SUBMODE_PSK_BPSK31;
		break;
	case ID_SUBMODE_PSK_QPSK31:
		s->symbollen = 256;
		s->qpsk		 = TRUE;
		break;
	case ID_SUBMODE_PSK_BPSK63:
		s->symbollen = 128;
		break;
	case ID_SUBMODE_PSK_BPSK125:
		s->symbollen = 64;
		break;
	case ID_SUBMODE_PSK_PSK63F:
		s->symbollen = 128;
		s->fec		 = TRUE;
		break;
	case ID_SUBMODE_PSK_PSK220F:
		s->symbollen = 36;
		s->fec		 = TRUE;
		break;
	}

	s->dcdbits = (32 * 256) / s->symbollen;

	s->fir1 = (s->symbollen == 256) ? 
		filter_init_float(PSK31_FIRLEN, s->symbollen >> 4, psk31_fir1c, psk31_fir1c) :
		filter_init_lowpass(PSK31_FIRLEN, s->symbollen >> 4, 1.0 / (double)s->symbollen);

	s->fir2 = filter_init_float(PSK31_FIRLEN, 1, psk31_fir2c, psk31_fir2c);

	if (!s->fir1 || !s->fir2) {
		psk31_free(s);
		return;
	}

	if (s->qpsk) {
		s->enc  = encoder_init(QPSK_K, QPSK_POLY1, QPSK_POLY2);
		s->dec1 = viterbi_init(QPSK_K, QPSK_POLY1, QPSK_POLY2);

		if (!s->enc || !s->dec1) {
			psk31_free(s);
			return;
		}
	} else if (s->fec) {
		s->enc  = encoder_init(PSKF_K, PSKF_POLY1, PSKF_POLY2);
		s->dec1 = viterbi_init(PSKF_K, PSKF_POLY1, PSKF_POLY2);
		s->dec2 = viterbi_init(PSKF_K, PSKF_POLY1, PSKF_POLY2);

		if (!s->enc || !s->dec1 || !s->dec2) {
			psk31_free(s);
			return;
		}

		viterbi_set_traceback(s->dec1, 45);
		viterbi_set_traceback(s->dec2, 45);
		viterbi_set_chunksize(s->dec1, 1);
		viterbi_set_chunksize(s->dec2, 1);
	}

	if ((s->txshape = malloc(s->symbollen * sizeof(double))) == NULL ||
		(s->txshape2 = malloc(s->symbollen * sizeof(double))) == NULL) {
		psk31_free(s);
		return;
	}

	// raised cosine shape for the transmitter
	for (i = 0; i < s->symbollen; ++ i)
		s->txshape[i] = (int)((0.5 * cos(i * M_PI / s->symbollen) + 0.5) * 32767);

    trx->modem = s;

	trx->txinit = psk31_txinit;
	trx->rxinit = psk31_rxinit;

	trx->txprocess = psk31_txprocess;
	trx->rxprocess = psk31_rxprocess;

	trx->destructor = psk31_destructor;

//	trx->samplerate = SampleRate;
	trx->bandwidth = (int)((float)(SampleRate << FREQ_FRAC_BITS) / (float)s->symbollen + 0.5f);
}
