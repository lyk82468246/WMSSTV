# WMSSTV v1.0.0 — Milestone 5 Release Readiness Notes

> **Status**: Build & verification complete (Milestones 1–5); public GitHub Release / git tag creation deferred pending final versioning decision.

## Highlights

- **10-Mode Pure Fixed-Point SSTV Engine** (`11025 Hz` default, also `16000 Hz`):
  - **Martin**: `M1` (VIS 44), `M2` (VIS 40) — `320×256`
  - **Scottie**: `S1` (VIS 60), `S2` (VIS 56) — `320×256`
  - **Robot**: `Robot 36` (VIS 8), `Robot 72` (VIS 12) — `320×240`
  - **PD (ISS-ready)**: `PD50` (VIS 93), `PD90` (VIS 99), `PD120` (VIS 95, `640×496`), `PD180` (VIS 96, `640×496`)
  - Automatic VIS detection + manual forced mode, blind SNR-adaptive LPF, flywheel line sync, and **±1.0% (±10,000 ppm) Auto Slant Correction** (`< 0.25 px` residual drift).
- **All Legacy PocketDigi 1.0.12 Digital Modes Preserved**:
  - PSK31/63/125, QPSK31, RTTY, CW, MFSK16/8, Olivia, Contestia, RTTYM, Feld-Hell, Throb/ThrobX, AX.25, RSID — switchable cleanly from `SSTV ↔ Digi Modes` with strict half-duplex sound-card mutual exclusion.
- **32 MB Slot-0 Safe & Multi-Platform Single Binary**:
  - One `ARMV4I` binary (`540 KB`, `/MT`, `/SUBSYSTEM:WINDOWSCE,5.00`, `HI_RES_AWARE CEUX`, zero static `aygshell.lib` / `imaging.lib`) runs on **CE 5.0**, **WM 5.0**, and **WM 6.x**.
  - High-resolution photo decoding (`stb_image`) routed through `wmsstv_large_alloc` (`VirtualAlloc` into WinCE `0x42000000+` shared region) and freed immediately after scaling; built-in QSL test card + 8×8 bitmap callsign overlay + PNG auto-save.
  - Portable `<exe_dir>\wmsstv.ini` persistence (survives CE5 cold-boot registry resets) + `BKL1:` wake lock.
- **Portrait, Landscape (`480×272`), and Pure CE5 Adaptive UI**:
  - Top `800–2600 Hz` FFT waterfall with `1200/1500/1900/2300 Hz` color markers and Peak/CLIP bar, 24-bit `CreateDIBSection` canvas, side-by-side layout on landscape screens, and `--force-ce5-shell` verified `CommandBar` fallback.
- **Optional SEH-Guarded Hardware DSP Plugins (`COREDLL.dll`-only)**:
  - `wmsstv_dsp_armv5te.dll` (`7.5 KB`, VS2008 `armasm.exe` `SMULBB`/`SMLABB`/`SMULWB`/`QADD`)
  - `wmsstv_dsp_vfpv2.dll` (`12 KB`, VS2008 KB947894 `/QRfpe-`, strict `d0-d15`)
  - `wmsstv_dsp_armv7.dll` (`9 KB`, WSL2 CeGCC 9.3.0 `-march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -mword-relocations`, strict `d0-d15`)
  - `wmsstv_dsp_x86_fp.dll` (Win32 desktop reference plugin)
  - Built-in `Tools → DSP Acceleration...` switcher and live A/B micro-benchmark dialog.

## Automated Verification Summary

- `scripts/build_x86.ps1` & `scripts/build_wm_arm.ps1`: 0 Error across Debug & Release; PE compliance & `dumpbin /disasm` verified on EXE and all 3 ARM plugins.
- `sstv_bench.exe`: 10/10 clean + 20/20 harsh tests PASS on **both** `generic_fixed_q15` and `x86_fp_plugin`, plus `ini_config`, `power_lock`, `large_alloc`, and 2M-sample SPSC stress tests.
- WM6 Professional ARMV4I Emulator (`CE 5.2.318`): `run_arm_bench.ps1` (SEH guard + 32–38× RTF), `run_wm_smoke.ps1`, `run_wm_gui_gate.ps1` (Portrait + `480×272` Landscape + pure CE5 CommandBar screenshots), and `test_cab_wm.ps1` (`wceload.exe /silent /noui` CAB install + Start Menu shortcut + installed-path smoke) all **PASS**.
