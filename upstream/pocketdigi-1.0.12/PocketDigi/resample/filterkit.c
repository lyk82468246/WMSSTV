#include "resample.h"
#include "filterkit.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

int FilterUp(short Imp[], short ImpD[], 
		     USHORT Nwing, BOOL Interp,
		     short *Xp, short Ph, short Inc)
{
    short *Hp, *Hdp = NULL, *End;
    short a = 0;
    int v, t;
    
    v=0;
    Hp = &Imp[Ph>>RESAMPLE_Na];
    End = &Imp[Nwing];
    if (Interp) {
	Hdp = &ImpD[Ph>>RESAMPLE_Na];
	a = Ph & RESAMPLE_Amask;
    }
    if (Inc == 1)		/* If doing right wing...              */
    {				/* ...drop extra coeff, so when Ph is  */
	End--;			/*    0.5, we don't do too many mult's */
	if (Ph == 0)		/* If the phase is zero...           */
	{			/* ...then we've already skipped the */
	    Hp += RESAMPLE_Npc;		/*    first sample, so we must also  */
	    Hdp += RESAMPLE_Npc;		/*    skip ahead in Imp[] and ImpD[] */
	}
    }
    if (Interp)
      while (Hp < End) {
	  t = *Hp;		/* Get filter coeff */
	  t += (((int)*Hdp)*a)>>RESAMPLE_Na; /* t is now interp'd filter coeff */
	  Hdp += RESAMPLE_Npc;		/* Filter coeff differences step */
	  t *= *Xp;		/* Mult coeff by input sample */
	  if (t & (1<<(RESAMPLE_Nhxn-1)))  /* Round, if needed */
	    t += (1<<(RESAMPLE_Nhxn-1));
	  t >>= RESAMPLE_Nhxn;		/* Leave some guard bits, but come back some */
	  v += t;			/* The filter output */
	  Hp += RESAMPLE_Npc;		/* Filter coeff step */
	  Xp += Inc;		/* Input signal step. NO CHECK ON BOUNDS */
      } 
    else 
      while (Hp < End) {
	  t = *Hp;		/* Get filter coeff */
	  t *= *Xp;		/* Mult coeff by input sample */
	  if (t & (1<<(RESAMPLE_Nhxn-1)))  /* Round, if needed */
	    t += (1<<(RESAMPLE_Nhxn-1));
	  t >>= RESAMPLE_Nhxn;		/* Leave some guard bits, but come back some */
	  v += t;			/* The filter output */
	  Hp += RESAMPLE_Npc;		/* Filter coeff step */
	  Xp += Inc;		/* Input signal step. NO CHECK ON BOUNDS */
      }
    return(v);
}

int FilterUD( short Imp[], short ImpD[],
		     USHORT Nwing, BOOL Interp,
		     short *Xp, short Ph, short Inc, USHORT dhb)
{
    short a;
    short *Hp, *Hdp, *End;
    int v, t;
    UINT Ho;
    
    v=0;
    Ho = (Ph*(UINT)dhb)>>RESAMPLE_Np;
    End = &Imp[Nwing];
    if (Inc == 1)		/* If doing right wing...              */
    {				/* ...drop extra coeff, so when Ph is  */
	End--;			/*    0.5, we don't do too many mult's */
	if (Ph == 0)		/* If the phase is zero...           */
	  Ho += dhb;		/* ...then we've already skipped the */
    }				/*    first sample, so we must also  */
				/*    skip ahead in Imp[] and ImpD[] */
    if (Interp)
      while ((Hp = &Imp[Ho>>RESAMPLE_Na]) < End) {
	  t = *Hp;		/* Get IR sample */
	  Hdp = &ImpD[Ho>>RESAMPLE_Na];  /* get interp (lower Na) bits from diff table*/
	  a = Ho & RESAMPLE_Amask;	/* a is logically between 0 and 1 */
	  t += (((int)*Hdp)*a)>>RESAMPLE_Na; /* t is now interp'd filter coeff */
	  t *= *Xp;		/* Mult coeff by input sample */
	  if (t & 1<<(RESAMPLE_Nhxn-1))	/* Round, if needed */
	    t += 1<<(RESAMPLE_Nhxn-1);
	  t >>= RESAMPLE_Nhxn;		/* Leave some guard bits, but come back some */
	  v += t;			/* The filter output */
	  Ho += dhb;		/* IR step */
	  Xp += Inc;		/* Input signal step. NO CHECK ON BOUNDS */
      }
    else 
      while ((Hp = &Imp[Ho>>RESAMPLE_Na]) < End) {
	  t = *Hp;		/* Get IR sample */
	  t *= *Xp;		/* Mult coeff by input sample */
	  if (t & 1<<(RESAMPLE_Nhxn-1))	/* Round, if needed */
	    t += 1<<(RESAMPLE_Nhxn-1);
	  t >>= RESAMPLE_Nhxn;		/* Leave some guard bits, but come back some */
	  v += t;			/* The filter output */
	  Ho += dhb;		/* IR step */
	  Xp += Inc;		/* Input signal step. NO CHECK ON BOUNDS */
      }
    return(v);
}
