#include <Windows.h>

// Applies a filter to a given sample when up-converting.
extern int FilterUp(
	short Imp[], short ImpD[], USHORT Nwing, BOOL Interp,
	short *Xp, short Inc, short Ph);

// Applies a filter to a given sample when up- or down-converting
int FilterUD(
	short Imp[], short ImpD[], USHORT Nwing, BOOL Interp,
	short *Xp, short Ph, short Inc, USHORT dhb);
