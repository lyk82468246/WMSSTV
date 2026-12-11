# WMSSTV Architecture (v1.0.0)

## 1. Layered Design

`WMSSTV` separates platform compatibility, DSP acceleration, real-time audio, legacy digital modems, fixed-point SSTV transceiver/session, and Win32/WinCE UI into clean C89/C++98 boundaries:

```text
+-----------------------------------------------------------------------+
|  UI Layer (src/ui/)                                                   |
|  - Main Window, Dual Workspace (SSTV <-> Digi), Menus, About          |
|  - sstv_view.{h,cpp}: Portrait/Landscape adaptive UI + 24-bit DIB     |
|  - dsp_dialog.{h,cpp}: Plugin selector & live A/B micro-benchmark     |
|  - sstv_smoke.cpp: Overlay dialog, CLI smoke & GUI capture gate       |
+-----------------------------------+-----------------------------------+
                                    |
+-----------------------------------v-----------------------------------+
|  Modem & Session Layer (src/modems/)                                  |
|  - sstv/: sstv_modes, sstv_tx, sstv_rx (10 modes, VIS, Auto Slant),   |
|           sstv_image (stb + large_alloc + 8x8 overlay), sstv_session  |
|  - legacy/: PocketDigi 1.0.12 (PSK, RTTY, CW, MFSK, Olivia, Hell,     |
|             Throb, AX.25, RSID, CAT, TRX PTT control)                 |
+-------------------+-------------------------------+-------------------+
                    |                               |
+-------------------v-----------+   +---------------v-------------------+
|  Audio Layer (src/audio/)     |   |  DSP HAL (src/dsp_hal/, plugins/) |
|  - spsc_ringbuf.h (lock-free) |   |  - dsp_abi.h (ABI v3 extern "C")  |
|  - audio_engine.{h,cpp}:      |   |  - cpu_probe + plugin_loader:     |
|    CALLBACK_EVENT thread,     |   |    SEH self_test, Slot-0 <=1 DLL  |
|    strict half-duplex FSM     |   |  - Optional DLLs: armv5te, vfpv2, |
|  - Legacy sndmodem (Digi)     |   |    armv7 (CeGCC), x86_fp          |
+-------------------+-----------+   +---------------+-------------------+
                    |                               |
+-------------------v-------------------------------v-------------------+
|  Platform & Common Layer (src/common/, src/platform/)                 |
|  - compat_types.h, ini_config.* (<exe_dir>\wmsstv.ini portable INI)   |
|  - i18n.{h,cpp}, i18n_keys.h (embedded RCDATA + <exe_dir>\lang\*.lang)|
|  - wm_shell_compat.* (dynamic aygshell.dll + --force-ce5-shell)       |
|  - large_alloc.* (WinCE >= 2 MB VirtualAlloc > 0x42000000 + realloc)  |
|  - power_lock.* (WinCE SystemIdleTimerReset + dynamic BKL1: D0)       |
+-----------------------------------------------------------------------+
```

## 2. Key Engineering Contracts

- **Unified WM5 / WM6 / CE5 Binary**: Compiled with VS2008 (`VC++ 9.0`, `/MT`, `/Ot`) using WM6 Professional SDK (`ARMV4I`) and linked with `/SUBSYSTEM:WINDOWSCE,5.00`, `HI_RES_AWARE CEUX`, and zero static `aygshell.lib` / `imaging.lib`.
- **32 MB Slot-0 & 64 KiB Stack Safety**: `wmsstv_large_alloc` routes `>= 2 MB` buffers (including `stb_image` multi-megapixel decode buffers) into WinCE's `0x42000000+` shared region while serving `< 2 MB` allocations via 8-byte aligned heap blocks; all DSP/session structs are heap-allocated with zero `>= 4 KiB` stack arrays.
- **Cross-Compiler ABI Isolation**: Optional plugins (`plugins/dsp_armv5te/`, `plugins/dsp_vfpv2/`, `plugins/dsp_armv7/`, `plugins/dsp_x86_fp/`) export only `wmsstv_dsp_query_plugin(WmsstvDspPluginInfo *)` with integer/raw-pointer kernel signatures. Every candidate DLL passes Win32 SEH `__try/__except(EXCEPTION_ILLEGAL_INSTRUCTION)` self-test before activation and is immediately `FreeLibrary`'d on rejection.
- **Packaging & Verification**: `packaging/wmsstv.inf` + `scripts/build_release.ps1` (`cabwiz.exe`), `scripts/run_arm_bench.ps1`, `scripts/run_wm_smoke.ps1`, `scripts/run_wm_gui_gate.ps1`, and `scripts/test_cab_wm.ps1`.
