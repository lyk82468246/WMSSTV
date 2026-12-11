/*
 *    crc32.h  --  32bit CCITT CRC
 *
 *    This file is part of PocketDigi.
 *
 *    the CRC routines are stolen from WAMPES by Dieter Deyke
 *
 *    PocketDigi is free software; you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation; either version 2 of the License, or
 *    (at your option) any later version.
 *
 *    PocketDigi is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with PocketDigi; if not, write to the Free Software
 *    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */

#pragma once

#include <windows.h>

/// add a 32bit CCITT CRC code at the end of the buffer
void append_crc_ccitt(unsigned char *buffer, int len);

/// add a 32bit CCITT CRC code at the end of the buffer
BOOL check_crc_ccitt(const unsigned char *buf, int cnt);
