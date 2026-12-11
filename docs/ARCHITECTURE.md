# WMSSTV Architecture

## 1. Layered Design

`WMSSTV` separates platform compatibility, DSP acceleration, real-time audio, legacy digital modems, future SSTV codecs, and Win32/WinCE UI into clean boundaries:

```text
+-----------------------------------------------------------------------+
|  UI Layer (src/ui/)                                                   |
|  - Main Window, Menus, Waterfall, RX/TX Text, Future SSTV Image View  |
|  - Win32 (desktop) & WinCE (WM5/WM6/CE5, HI_RES_AWARE)                |
+-----------------------------------+-----------------------------------+
                                    |
+-----------------------------------v-----------------------------------+
|  Modem & Session Layer (src/modems/)                                  |
|  - legacy/: PocketDigi 1.0.12 (PSK, RTTY, CW, MFSK, Olivia, Hell,     |
|             Throb, AX.25, RSID, resample, fixed-point DSP)            |
|  - sstv/  : (Milestone 2+) Fixed-point Martin/Scottie/Robot/PD engine |
+-------------------+-------------------------------+-------------------+
                    |                               |
+-------------------v-----------+   +---------------v-------------------+
|  Audio Layer (src/audio/)     |   |  DSP HAL (src/dsp_hal/)           |
|  - M1: Legacy sndmodem +      |   |  - dsp_abi.h (pure extern "C"     |
|        samplerate (8/11/44k)  |   |    kernel dispatch table)         |
|  - M2: CALLBACK_EVENT thread  |   |  - cpu_probe.{h,cpp} (SEH probe + |
|        + SPSC ring buffer +   |   |    generic ARMV4I fallback)       |
|        half-duplex state mach |   |  - Optional DLL plugin loader     |
+-------------------+-----------+   +---------------+-------------------+
                    |                               |
+-------------------v-------------------------------v-------------------+
|  Platform & Common Layer (src/common/, src/platform/)                 |
|  - compat_types.h       : VC9 (C89/C++98) & GCC fixed-width types     |
|  - wm_shell_compat.*    : Dynamic LoadLibrary(aygshell.dll) shim      |
|  - large_alloc.*        : WinCE >= 2 MB VirtualAlloc (>0x42000000)    |
+-----------------------------------------------------------------------+
```

## 2. Repository Layout

- `upstream/pocketdigi-1.0.12/`: Verbatim upstream PocketDigi 1.0.12 archive (read-only reference).
- `third_party/PicoSSTV/`: MIT-licensed fixed-point SSTV reference library (`sstv_library/`).
- `third_party/stb/`: MIT/Unlicense `stb_image.h` and `stb_image_write.h`.
- `src/common/`: Cross-compiler/cross-platform base definitions (`compat_types.h`).
- `src/platform/`: OS/hardware abstraction (`wm_shell_compat.{h,cpp}`, `large_alloc.{h,cpp}`).
- `src/dsp_hal/`: Pure C DSP kernel ABI (`dsp_abi.h`) and runtime CPU feature probe + fallback dispatch (`cpu_probe.{h,cpp}`).
- `src/audio/`: Sound card I/O and sample-rate configuration (`sndmodem.{h,c}`, `samplerate.{h,c}`).
- `src/modems/legacy/`: Adapted PocketDigi modems (`psk31/`, `rtty/`, `cw/`, `mfsk/`, `olivia/`, `feld/`, `throb/`, `ax25/`), `misc/`, `resample/`, and core transceiver dispatcher (`trx.{h,c}`, `trxctrl.{h,c}`, `cat.{h,c}`).
- `src/ui/`: Main window, waterfall, dialogs, QSO/log/macro UI, desktop Win32 entry (`PocketDigiWin32.cpp`), and platform resources (`wmsstv_win32.rc`, `wmsstv_ce.rc`, `res/`).
- `tests/sstv_bench/`: Win32 x86 console self-test and benchmark harness (`main.cpp`).
- `build/vs2008/`: Authoritative Visual Studio 2008 solution (`WMSSTV.sln`) and project files (`WMSSTV.vcproj`, `sstv_bench.vcproj`).
- `scripts/`: Automated build & verification scripts (`build_x86.ps1`, `build_wm_arm.ps1`).
- `docs/`: Toolchain report (`toolchain_detected.md`), upstream audit (`pocketdigi_audit.md`), and this document (`ARCHITECTURE.md`).

## 3. Platform Compatibility Strategy

### Unified WM5 / WM6 / CE5 Binary
1. Compiled with `Windows Mobile 6 Professional SDK (ARMV4I)` and `/MT` (static CRT).
2. Linked with `/SUBSYSTEM:WINDOWSCE,5.00` so the PE loader accepts the binary on CE 5.0 (`5.00`), WM 5.0 (`5.01`), and WM 6.x (`5.02`).
3. Never links `aygshell.lib` or `imaging.lib`. `wm_shell_compat.cpp` calls `LoadLibrary(L"aygshell.dll")` lazily once and resolves `SHCreateMenuBar`, `SHInitDialog`, `SHHandleWMActivate`, `SHHandleWMSettingChange`, `SHSipInfo`, and `SHRecognizeGesture` via `GetProcAddress`. On pure WinCE 5.0 where `aygshell.dll` is absent (or missing specific exports), the shims safely return `FALSE`/`0`, triggering PocketDigi's built-in `CommandBar_Create` menu fallback.
4. `src/ui/wmsstv_ce.rc` embeds `HI_RES_AWARE CEUX {1}` so VGA/WVGA displays render natively without pixel doubling.

### Large Buffer Management (`>= 2 MB`)
WinCE 5.x/WM5/WM6 limits each process slot (Slot 0) to 32 MB, including EXE/DLL mappings, thread stacks, and CRT heap. `wmsstv_large_alloc(size)` checks `size >= WMSSTV_LARGE_ALLOC_THRESHOLD` (`2 * 1024 * 1024` bytes):
- On WinCE (`_WIN32_WCE`): reserves via `VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS)` — which the WinCE kernel places in the shared large-memory area above `0x42000000`, outside the 32 MB Slot-0 heap — and commits pages via `VirtualAlloc(base, size, MEM_COMMIT, PAGE_READWRITE)`.
- On Win32 desktop or for `< 2 MB`: uses standard `VirtualAlloc` / `malloc` with tracked metadata so `wmsstv_large_free` always releases cleanly.

### DSP HAL & Optional Accelerated Plugins
`src/dsp_hal/dsp_abi.h` defines a versioned, pure `extern "C"` struct (`wmsstv_dsp_vtable_t`) containing core DSP primitives (`fir_q15`, `goertzel_q15`, `demod_fm_q15`, `nco_mix_q15`).
- Default implementation: portable C89 fixed-point reference kernels compiled directly into the main binary (`ARMV4I` safe).
- CPU probing (`src/dsp_hal/cpu_probe.cpp`): inspects `IsProcessorFeaturePresent(...)` and executes bounded SEH-guarded probes (`__try` / `__except(EXCEPTION_ILLEGAL_INSTRUCTION)`) for ARMv5TE/WMMX/VFPv2 detection without risking unhandled crashes on misreporting OEM BSPs.
- Future acceleration DLLs (e.g., `wmsstv_dsp_vfp.dll`, `wmsstv_dsp_wmmx.dll`) export `int wmsstv_dsp_plugin_query(wmsstv_dsp_vtable_t *out_table)` with `-mfloat-abi=softfp` and strict VFPv2 (`d0-d15`) bounds.

## 4. Roadmap Beyond Milestone 1
- **Milestone 2**: Replace `CALLBACK_WINDOW` audio with `CALLBACK_EVENT` + high-priority audio thread + lock-free SPSC ring buffer; implement fixed-point SSTV encoder/decoder (Martin M1/M2, Scottie S1/S2, Robot 36, PD120) and automated WAV loopback verification inside `sstv_bench.exe`.
- **Milestone 3**: SSTV image view UI, `stb_image` / `stb_image_write` integration via `large_alloc`, high-DPI/rotation layout polish, and optional hardware DSP plugin DLLs.
