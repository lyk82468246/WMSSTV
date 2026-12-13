/*
 * sstv_session.h -- Threaded real-time SSTV RX/TX session manager,
 *                   800..2600 Hz waterfall spectrum, and offline WAV decode/export
 *
 * Strictly VC++ 9.0 (C++98) compatible. Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_SSTV_SESSION_H
#define WMSSTV_SSTV_SESSION_H

#include "../../common/compat_types.h"
#include "sstv_modes.h"
#include "sstv_image.h"
#include <windows.h>

WMSSTV_EXTERN_C_BEGIN

#define WMSSTV_SPEC_BINS       96
#define WMSSTV_SPEC_FREQ_MIN   800
#define WMSSTV_SPEC_FREQ_MAX   2600

#define WM_APP_SSTV_SCANLINE   (WM_APP + 0x41) /* wParam=y_start, lParam=y_end */
#define WM_APP_SSTV_SPECTRUM   (WM_APP + 0x42) /* new 96-bin waterfall row ready */
#define WM_APP_SSTV_STATUS     (WM_APP + 0x43) /* state/VIS/progress/complete update */

typedef enum wmsstv_session_state_t {
	WMSSTV_SESS_IDLE = 0,
	WMSSTV_SESS_RX   = 1,
	WMSSTV_SESS_TX   = 2
} wmsstv_session_state_t;

typedef void (*wmsstv_ptt_cb_t)(void *user_data, int ptt_on);

typedef struct wmsstv_session_snapshot_t {
	wmsstv_session_state_t state;
	wmsstv_sstv_mode_id_t  active_mode;
	wmsstv_sstv_mode_id_t  forced_mode;     /* WMSSTV_MODE_UNKNOWN = Auto VIS */
	int                    sync_locked;
	int                    receiving_image;
	uint16_t               rx_width;
	uint16_t               rx_height;
	uint16_t               rx_lines;
	uint16_t               tx_width;
	uint16_t               tx_height;
	uint16_t               tx_progress_pct; /* 0..100 */
	int32_t                current_freq_hz;
	int32_t                estimated_slant_ppm;
	int32_t                manual_freq_offset_hz;
	int32_t                manual_slant_ppm;
	int                    auto_slant;
	int                    auto_save_png;
	int                    keep_backlight;
	int                    image_fit_mode;  /* WMSSTV_IMG_FIT_* */
	int16_t                peak_level;
	int                    clipped;
	uint32_t               rx_overruns;
	uint32_t               tx_underruns;
	uint32_t               images_completed;
	wchar_t                last_saved_path[MAX_PATH];
} wmsstv_session_snapshot_t;

typedef struct wmsstv_sstv_session_t wmsstv_sstv_session_t;

wmsstv_sstv_session_t *wmsstv_sstv_session_create(HWND notify_hwnd, wmsstv_ptt_cb_t ptt_cb, void *ptt_ud);
void                   wmsstv_sstv_session_destroy(wmsstv_sstv_session_t *sess);

/* Runtime RX / TX controls (strict half-duplex via audio_engine). */
int  wmsstv_sstv_session_start_rx(wmsstv_sstv_session_t *sess);
int  wmsstv_sstv_session_start_tx(wmsstv_sstv_session_t *sess, wmsstv_sstv_mode_id_t mode);
void wmsstv_sstv_session_stop(wmsstv_sstv_session_t *sess);
void wmsstv_sstv_session_resync_rx(wmsstv_sstv_session_t *sess);

/* Configuration controls. */
void wmsstv_sstv_session_set_forced_mode(wmsstv_sstv_session_t *sess, wmsstv_sstv_mode_id_t mode);
void wmsstv_sstv_session_set_adjustments(wmsstv_sstv_session_t *sess, int32_t freq_hz, int32_t slant_ppm, int auto_slant);
void wmsstv_sstv_session_set_options(wmsstv_sstv_session_t *sess, int auto_save_png, int keep_backlight);
void wmsstv_sstv_session_set_image_fit(wmsstv_sstv_session_t *sess, int image_fit_mode);
void wmsstv_sstv_session_set_overlay(wmsstv_sstv_session_t *sess, const wmsstv_overlay_cfg_t *cfg);
void wmsstv_sstv_session_get_overlay(wmsstv_sstv_session_t *sess, wmsstv_overlay_cfg_t *out_cfg);

/* TX image preparation (loaded file or built-in test card, with overlay applied). */
int  wmsstv_sstv_session_load_tx_image_w(wmsstv_sstv_session_t *sess, const wchar_t *path, wmsstv_sstv_mode_id_t mode);
int  wmsstv_sstv_session_prepare_test_card(wmsstv_sstv_session_t *sess, wmsstv_sstv_mode_id_t mode);
int  wmsstv_sstv_session_rebuild_tx_preview(wmsstv_sstv_session_t *sess, wmsstv_sstv_mode_id_t mode);

/* Offline WAV decode (feeds sstv_rx & updates RX frame) and TX WAV export. */
int  wmsstv_sstv_session_decode_wav_w(wmsstv_sstv_session_t *sess, const wchar_t *wav_path);
int  wmsstv_sstv_session_export_tx_wav_w(wmsstv_sstv_session_t *sess, wmsstv_sstv_mode_id_t mode, const wchar_t *wav_path);

/* Save current RX frame to PNG (if path==NULL, uses auto `<exe_dir>\SavedSSTV\...`). */
int  wmsstv_sstv_session_save_rx_png_w(wmsstv_sstv_session_t *sess, const wchar_t *path_or_null);

/* Thread-safe snapshots for UI rendering. */
void wmsstv_sstv_session_get_snapshot(wmsstv_sstv_session_t *sess, wmsstv_session_snapshot_t *out_snap);
int  wmsstv_sstv_session_copy_spectrum(wmsstv_sstv_session_t *sess, uint8_t out_bins[WMSSTV_SPEC_BINS]);
int  wmsstv_sstv_session_copy_frame_bgr(wmsstv_sstv_session_t *sess, int want_tx, uint8_t *dst_bgr_topdown,
	uint16_t max_w, uint16_t max_h, uint16_t *out_w, uint16_t *out_h);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_SSTV_SESSION_H */
