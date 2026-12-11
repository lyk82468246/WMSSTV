/*
 * dsp_dialog.h -- Programmatic high-DPI DSP Acceleration & Benchmark dialog
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero static aygshell.lib dependency.
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_DSP_DIALOG_H
#define WMSSTV_DSP_DIALOG_H

#include "../common/compat_types.h"
#include <windows.h>

WMSSTV_EXTERN_C_BEGIN

#define ID_TOOLS_DSP_BENCH 34050

/* Show modal DSP Acceleration Settings & Live A/B Benchmark dialog. */
void wmsstv_show_dsp_dialog(HWND hParent, HINSTANCE hInst);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_DSP_DIALOG_H */
