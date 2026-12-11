/*
 *    ascii.h  --  ASCII table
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

static TCHAR *ascii[32] = {
	_T("<NUL>"), _T("<SOH>"), _T("<STX>"), _T("<ETX>"),
	_T("<EOT>"), _T("<ENQ>"), _T("<ACK>"), _T("<BEL>"),
	_T("<BS>"),  _T("\t"),    _T("\n"),    _T("<VT>"), 
	_T("<FF>"),  _T("\r"),    _T("<SO>"),  _T("<SI>"),
	_T("<DLE>"), _T("<DC1>"), _T("<DC2>"), _T("<DC3>"),
	_T("<DC4>"), _T("<NAK>"), _T("<SYN>"), _T("<ETB>"),
	_T("<CAN>"), _T("<EM>"),  _T("<SUB>"), _T("<ESC>"),
	_T("<FS>"),  _T("<GS>"),  _T("<RS>"),  _T("<US>")
};
