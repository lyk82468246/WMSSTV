/*
 * sstv_view.h -- High-DPI adaptive SSTV workspace view (WinCE / WM5 / WM6 / Win32)
 *
 * Renders live 800..2600 Hz waterfall with frequency markers (1200/1500/1900/2300 Hz),
 * 24-bit CreateDIBSection SSTV canvas, compact controls, callsign overlay dialog,
 * and CLI smoke-test helpers.
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_SSTV_VIEW_H
#define WMSSTV_SSTV_VIEW_H

#include "../common/compat_types.h"
#include "../modems/sstv/sstv_session.h"
#include <windows.h>

WMSSTV_EXTERN_C_BEGIN

/* Command IDs for SSTV menu & dual-workspace integration (safe high range) */
#define ID_WORKSPACE_SSTV         34000
#define ID_WORKSPACE_DIGI         34001
#define ID_SSTV_START_RX          34010
#define ID_SSTV_START_TX          34011
#define ID_SSTV_STOP              34012
#define ID_SSTV_RESYNC            34013
#define ID_SSTV_LOAD_IMAGE        34020
#define ID_SSTV_LOAD_TESTCARD     34021
#define ID_SSTV_SAVE_PNG          34022
#define ID_SSTV_DECODE_WAV        34023
#define ID_SSTV_OVERLAY_DLG       34024
#define ID_SSTV_FIT_LETTERBOX     34025
#define ID_SSTV_FIT_CROP          34026
#define ID_SSTV_FIT_STRETCH       34027
#define ID_SSTV_SLANT_AUTO        34030
#define ID_SSTV_SLANT_MINUS       34031
#define ID_SSTV_SLANT_PLUS        34032
#define ID_SSTV_SLANT_ZERO        34033
#define ID_SSTV_OPT_AUTOSAVE      34040
#define ID_SSTV_OPT_BACKLIGHT     34041

typedef struct wmsstv_sstv_view_t wmsstv_sstv_view_t;

/* Register window class and create/destroy SSTV workspace child view. */
int                 sstv_view_register_class(HINSTANCE hInst);
wmsstv_sstv_view_t *sstv_view_create(HWND hParent, HINSTANCE hInst, wmsstv_ptt_cb_t ptt_cb, void *ptt_ud);
void                sstv_view_destroy(wmsstv_sstv_view_t *view);

/* Visibility, layout, and active session lifecycle (for strict sound-card mutual exclusion). */
HWND sstv_view_hwnd(const wmsstv_sstv_view_t *view);
void sstv_view_show(wmsstv_sstv_view_t *view, int show);
void sstv_view_resize(wmsstv_sstv_view_t *view, int x, int y, int w, int h);
void sstv_view_stop_audio(wmsstv_sstv_view_t *view);
void sstv_view_on_wakeup(wmsstv_sstv_view_t *view);
void sstv_view_on_hibernate(wmsstv_sstv_view_t *view);
void sstv_view_sync_callsign_from_stninfo(wmsstv_sstv_view_t *view, const wchar_t *callsign_w);

/* Handle SSTV menu commands (returns 1 if handled, 0 otherwise). */
int  sstv_view_handle_command(wmsstv_sstv_view_t *view, int cmd_id);
void sstv_view_update_menu_checks(const wmsstv_sstv_view_t *view, HMENU hMenu);
void sstv_view_retranslate(wmsstv_sstv_view_t *view);
void sstv_view_set_smartphone_mode(wmsstv_sstv_view_t *view, int is_smartphone);
int  sstv_view_pretranslate_msg(wmsstv_sstv_view_t *view, MSG *msg);

/* Optional CLI headless smoke entrypoints:
 *   --smoke-decode <in.wav> <out.png> <log.txt>
 *   --smoke-tx-card <callsign> <mode> <out.wav> <log.txt>
 * Returns 1 if a smoke command was recognized and executed (with exit code in *out_exit),
 * or 0 to proceed with normal GUI startup. */
int  sstv_view_try_cli_smoke(const wchar_t *cmd_line, int *out_exit);

/* Populate SSTV canvas from a WAV file + sample waterfall rows (for --gui-capture). */
int  sstv_view_gui_capture_feed(wmsstv_sstv_view_t *view, const wchar_t *wav_path);

/* Capture an HWND client/window area via GDI BitBlt and save as PNG. */
int  wmsstv_capture_hwnd_to_png_w(HWND hWnd, const wchar_t *out_png_path);

/* Resize SSTV view to target w x h (e.g. 480x272), render full layout to PNG (unclipped even on QVGA). */
int  sstv_view_capture_size_png_w(wmsstv_sstv_view_t *view, int w, int h, const wchar_t *out_png_path);

/* Enhanced WMSSTV v1.0.0 About dialog (version, GPLv2, credits, CPU/DSP, memory). */
void wmsstv_show_about_dialog(HWND hParent, HINSTANCE hInst);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_SSTV_VIEW_H */
