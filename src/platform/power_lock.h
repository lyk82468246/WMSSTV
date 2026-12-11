/*
 * power_lock.h -- Cross-platform WinCE / Win32 sleep & backlight wake lock
 *
 * Keeps CPU and optional display backlight awake during active SSTV RX/TX
 * without statically binding WinCE power-manager ordinals that may vary on CE5.
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_POWER_LOCK_H
#define WMSSTV_POWER_LOCK_H

#include "../common/compat_types.h"

WMSSTV_EXTERN_C_BEGIN

/* Acquire wake lock (keep_backlight != 0 keeps screen backlight in D0). */
void wmsstv_power_lock_acquire(int keep_backlight);

/* Periodically reset idle timer while wake lock is active (safe to call from timer/worker). */
void wmsstv_power_lock_pulse(void);

/* Release wake lock and restore normal power management. Safe to call repeatedly. */
void wmsstv_power_lock_release(void);

/* Returns 1 if wake lock is currently active, 0 otherwise. */
int  wmsstv_power_lock_is_active(void);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_POWER_LOCK_H */
