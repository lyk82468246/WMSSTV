# Upstream PocketDigi 1.0.12 Technical Audit

Audited source: `upstream/pocketdigi-1.0.12/` (extracted verbatim from SourceForge `PocketDigi-1.12-src.zip`, 419,620 bytes, 174 files).

## 1. Directory Inventory & Legacy Project Configuration

- **Top-level layout**:
  - `PocketDigi/`: Main Win32 / PocketPC application source (~60 `.c`/`.cpp` files + headers + resources).
  - `dxccdb/`: Standalone helper tool to build `dxccdata.bin` from `master.txt`.
  - Legacy project files:
    - `PocketDigi/PocketDigi.vcp` + `PocketDigi.vcw`: eMbedded Visual C++ 3/4 project targeting PocketPC (`ARM`, `x86`), HPC2000 (`ARM`), and HPCPro (`ARM`, `SH3`). Note that `PocketDigi.vcp` is slightly stale relative to 1.0.12 source renames (still lists `main\main.c` and `olivia\*.c`, whereas the files in the archive are `main.cpp` and `olivia\*.cpp`).
    - `PocketDigi/PocketDigiWin32.vcproj` + `PocketDigi.sln`: Visual Studio 2008 (`Version="9.00"`) Win32 desktop project (`CharacterSet="2"` MBCS, `RuntimeLibrary="0"/"1"` `/MT`/`/MTd`, linking `winmm.lib comctl32.lib`).
- **UI framework**: **Pure Win32 API + Common Controls (`Use_MFC = 0`)**. There is **zero MFC dependency** anywhere in PocketDigi (only two leftover `#define AFXCE_*` constants in `newres.h`).

### Source Subdirectories
| Directory | Contents | Language |
| :--- | :--- | :--- |
| `main/` | App entry (`main.cpp`), audio (`sndmodem.c`, `samplerate.c`), modem dispatcher (`trx.c`), waterfall (`waterfall.c`, `ColorTable.c`), CAT (`cat.c`, `trxctrl.c`), QSO/log/macros/dialogs | C + `main.cpp` |
| `psk31/` | BPSK31/63/125, QPSK31, PSK63F/125F (`psk31.c`, `psk31rx.c`, `psk31tx.c`, `varicode.c`, `coeff.c`) | C |
| `rtty/` | RTTY 45/50 baud (`rtty.c`, `rttyrx.c`, `rttytx.c`, `baudot.c`, `rttypar.c`) | C |
| `cw/` | CW decoder/encoder (`cw.c`, `cwrx.c`, `cwtx.c`, `morse.c`) | C |
| `mfsk/` | MFSK16/8 (`mfsk.c`, `mfskrx.c`, `mfsktx.c`, `interleave.c`, `mfskvaricode.c`) | C |
| `olivia/` | Olivia, Contestia, RTTYM (`olivia.cpp`, `oliviarx.cpp`, `oliviatx.cpp`, `rttym.c`, headers) | C++ / C |
| `feld/` | Feld-Hell & FM-Hell (`feld.c`, `feldrx.c`, `feldtx.c`) | C |
| `throb/` | Throb / ThrobX (`throb.c`, `throbrx.c`, `throbtx.c`, `tab.c`) | C |
| `ax25/` | AX.25 / Bell 202 (`ax25.c`, `ax25rx.c`, `ax25tx.c`) | C |
| `misc/` | Fixed-point math, `int_fft`, `kiss_fft` (unused in project), `sfft`, `filter`, `viterbi`, `mixer`, `rsid`, `crc32`, `dxcclookup`, `winsupport` | C |
| `resample/` | Polyphase bandlimited resampler (`resample.c`, `filterkit.c`) | C |

## 2. Audio Capture & Playback (`main/sndmodem.{h,c}`, `main/samplerate.{h,c}`)

### Threading & Callback Architecture (High Priority for Milestone 2 Refactor)
- Opens `waveInOpen` / `waveOutOpen` with **`CALLBACK_WINDOW`** targeting the main window `pModem->hWnd`.
- `WndProc` in `main/main.cpp` handles `MM_WIM_DATA`, `MM_WIM_CLOSE`, `MM_WOM_DONE`, `MM_WOM_CLOSE` directly on the **UI thread**!
- Inside `sndmodem_wim_data()` (on the UI thread), it synchronously runs:
  1. History buffer copy (`pHistory`);
  2. RX resampling (`resample_buffer`);
  3. Waterfall FFT + DIB update (`waterfall_set_data`);
  4. All active channel demodulators (`aChannels[i]->rxprocess(...)`);
  5. Optional RSID detection (`rsid_search`).
- **Risk**: Any modal menu, dialog, SIP resize, or GDI paint stall directly starves `waveIn`/`waveOut`, causing dropped samples during SSTV reception (which requires tight phase/line-sync continuity). Milestone 2 must migrate this to `CALLBACK_EVENT` + dedicated high-priority audio thread + lock-free SPSC ring buffers.

### Buffer Sizing & Half-Duplex Behavior
- WinCE defaults (`sndmodem_init`): `nBuffersIn = 8`, `nBuffersOut = 16`, `nBufSize = 4000` bytes (2000 samples = 250 ms at 8 kHz), `nBufOutPrefetch = 3`.
- Win32 defaults: `nBuffersIn = 32`, `nBuffersOut = 64`, `nBufSize = 1000` bytes (500 samples = 62.5 ms at 8 kHz).
- Half-duplex switching (`sndmodem_stop_recording` / `sndmodem_stop_playing`) drains pending `MM_WIM_*` / `MM_WOM_*` messages via `PeekMessage` loops before `waveInClose` / `waveOutClose`.
- **Two latent bugs discovered in upstream `sndmodem.c`**:
  1. `wfx.nAvgBytesPerSec = 16000;` is hardcoded in both `sndmodem_start_recording` (line 240) and `sndmodem_start_playing` (line 335), even when `m_SampleRate.nSampleRate` is `11025` or `44100` (should be `nSamplesPerSec * wfx.nBlockAlign`).
  2. `sndmodem_start_playing` (line 325) checks `waveInGetNumDevs()` instead of `waveOutGetNumDevs()`.

### Hardcoded Sample-Rate Assumptions
- Internal DSP rate for **all** legacy modems and waterfall is hardcoded to **8000 Hz**:
  - `main/trx.h:286`: `trx_freq2phase()` hardcodes `33554` (`2^32 / (8000 << 4)`).
  - `main/waterfall.c:183-210`: `GetMultFreqToPos()` / `GetMultPosToFreq()` hardcode 8000 Hz bin scaling.
  - `feld/feld.h:30`: `#define SampleRate 8000` (and fixed-point `DownSampleInc` / `UpSampleInc`).
  - `psk31/`, `rtty/`, `cw/`, `mfsk/`, `olivia/`, `throb/`, `ax25/`: filter taps, NCO increments, and symbol lengths assume 8000 Hz.
  - `misc/rsid.c` & `main/sndmodem.c:133`: RSID assumes **11025 Hz** (fed via `m_SampleRate.pResampleRsId`).
  - `main/sndmodem.c:437`: replay history buffer size hardcodes `16000.0f` bytes/sec.
- Hardware audio sample rate is configurable in `samplerate.c` (`8000`, `11025`, or `44100` Hz with PPM calibration) and converted to 8000 Hz / 11025 Hz via `resample/`. This provides a natural insertion point for SSTV at 11025 Hz or 12000 Hz / 44100 Hz in Milestone 2 without breaking legacy 8 kHz modems.

## 3. Modem Architecture & Mode Switching (`main/trx.{h,c}`)

- Uses a **C function-pointer vtable** inside `struct _Trx` (`typedef struct _Trx Trx`):
  - `void *modem;` (opaque per-mode state)
  - `void (*txinit)(Trx *trx);`
  - `void (*rxinit)(Trx *trx);`
  - `int  (*txprocess)(Trx *trx);`
  - `int  (*rxprocess)(Trx *trx, short *buf, int len);`
  - `int  (*draw_monitor)(Trx *trx, HWND hWnd, HDC hDC);`
  - `void (*destructor)(Trx *trx);`
- Mode switching happens in `trx_initmodem(Trx *trx)` (`main/trx.c`), which frees the old modem via `trx->destructor(trx)` and switches on `trx->mode` (`MODE_PSK`, `MODE_RTTY`, `MODE_CW`, `MODE_MFSK16`, `MODE_MFSK8`, `MODE_FELDHELL`, `MODE_FMHELL`, `MODE_THROB`, `MODE_THROBX`, `MODE_OLIVIA`, `MODE_CONTESTIA`, `MODE_RTTYM`, `MODE_AX25`; `MODE_MT63` is declared in enum but commented out).
- **Memory footprint note**: `struct _Trx` embeds `UINT aLineReceived[1024 * 64]` (256 KiB inline!). `Trx` is always heap-allocated (`trx_new`), so it avoids blowing WinCE's 64 KiB thread stack, but each extra concurrent RX channel consumes >256 KiB from the 32 MB Slot-0 process space.

## 4. Waterfall & Main Window UI (`main/waterfall.c`, `main/main.cpp`)

- **Main window (`main/main.cpp`)**:
  - `WinMain` (on WinCE) / `SimWinMain` + `PocketDigiWin32.cpp` `WinMain` (on Win32) drives a standard `GetMessage` loop with `sliderpopup_pretranslate_message` and `main_pretranslate_message`.
  - Layout (`DoLayout`) places the waterfall in the top 1/3 of the client area and active/background `Trx` child windows below it.
  - On PocketPC (`WIN32_PLATFORM_PSPC`), uses a 3-tier fallback for bottom menu bar creation: `SHCreateMenuBar` (type 1/2) -> `CommandBar_Create` (type 3, HPC/CE fallback).
- **Waterfall (`main/waterfall.c`)**:
  - Uses integer FFT (`misc/int_fft.c`) with configurable FFT lengths (`256` to `4096`), vertical or horizontal scrolling, and a 24-bit single-scanline `CreateDIBSection` blitted line-by-line during `WM_PAINT`.
  - `AllocPixbuf` stores `COLORREF` history (`nHeight * fftlen / 2 * 4` bytes; e.g., at 4096 FFT and 200 px tall = 1.6 MB). Still under the 2 MB `large_alloc` threshold, but worth watching on WVGA portrait/landscape screens.
- **High-DPI gap**: `PocketDigi-ce.rc` omits `HI_RES_AWARE CEUX {1}`, causing WM6 VGA/WVGA devices to run in 2x pixel-doubled emulation mode. Our adapted `src/ui/wmsstv_ce.rc` explicitly includes `HI_RES_AWARE CEUX {1}`.

## 5. `aygshell.dll` & Legacy WinCE API Dependencies

Full static audit of `aygshell.dll` symbols referenced in PocketDigi 1.0.12 reveals **only 6 runtime functions**:

| Symbol | Call Sites | Dynamic Shim / CE5 Fallback Strategy |
| :--- | :--- | :--- |
| `SHCreateMenuBar` | `about.c`, `dlggen.c`, `main.cpp`, `trxctrl.c` | Dynamic `GetProcAddress`; on failure returns `FALSE` so `main.cpp` falls back to `CommandBar_Create` / `CommandBar_InsertMenubar` |
| `SHInitDialog` | `dlggen.c` | Dynamic `GetProcAddress`; no-op fallback (`FALSE`) on CE5/desktop |
| `SHHandleWMActivate` | `dlggen.c`, `main.cpp` | Dynamic `GetProcAddress`; no-op fallback (`FALSE`) |
| `SHHandleWMSettingChange` | `dlggen.c`, `main.cpp` | Dynamic `GetProcAddress`; no-op fallback (`FALSE`) |
| `SHSipInfo` | `main.cpp` (`DoLayout`) | Dynamic `GetProcAddress`; fallback zeros `fdwFlags` (SIP down) or queries `SipGetInfo` if available |
| `SHRecognizeGesture` | `trx.c`, `waterfall.c` | Dynamic `GetProcAddress`; returns `0` (no tap-and-hold menu) on CE5 without aygshell |

Other WinCE-specific details:
- `SHGetMenu` / `SHGetSubMenu`: Pure `SendMessage` macros (`SHCMBM_GETMENU` / `SHCMBM_GETSUBMENU`) in `WinCE-Defines.h` — zero DLL import.
- `SHGetSpecialFolderPath` (`misc/winsupport.c`): Exported directly by `coredll.dll` on WinCE 5.0 / WM5 / WM6 (and `shell32.dll` on Win32) — no `aygshell.lib` needed.
- `CommandBar_*` (`main.cpp`): Exported by `commctrl.dll` (`commctrl.lib`), present on all CE5/WM5/WM6 images.
- `<Notify.h>` (`main.cpp`): Included only for `CeRunAppAtEvent` (wake-up notification); exported by `coredll.dll`.
- `PocketDigiWin32.cpp`: Defines a stub `trx_set_scope` for Win32; also `main/main.cpp` must guard `WinMain` vs `SimWinMain` cleanly across WinCE and Win32.
