# WMSSTV — All-Mode Amateur Digital Radio & SSTV Transceiver for Windows Mobile / WinCE

**English** | [简体中文](README.md)

**WMSSTV** is an open-source (GPLv2) amateur digital radio and **SSTV (Slow-Scan Television)** transceiver targeting retro **Windows Mobile 6.x / Windows Mobile 5.0 / Windows CE 5.0 (`ARMV4I`)** handhelds as well as **Win32 (`x86`)** desktops, modernized from **PocketDigi 1.0.12**.

---

## Key Features

- **10-Mode Pure Fixed-Point SSTV Engine (`11025 Hz` default)**:
  - **Martin**: `M1` (VIS 44), `M2` (VIS 40) — `320×256`
  - **Scottie**: `S1` (VIS 60), `S2` (VIS 56) — `320×256`
  - **Robot**: `Robot 36` (VIS 8), `Robot 72` (VIS 12) — `320×240`
  - **PD (ISS-ready)**: `PD50` (VIS 93), `PD90` (VIS 99), `PD120` (VIS 95, `640×496`), `PD180` (VIS 96, `640×496`)
  - Automatic VIS detection + manual forced mode, blind SNR-adaptive LPF, flywheel sync, and **±1.0% (±10,000 ppm) Auto Slant Correction** (`< 0.25 px` residual drift).
- **All Legacy PocketDigi Digital Modes Retained**:
  - PSK31/63/125, QPSK31, RTTY, CW, MFSK16/8, Olivia, Contestia, RTTYM, Feld-Hell, Throb/ThrobX, AX.25, and RSID, with one-click **SSTV ↔ Digi Modes** switching and strict half-duplex sound-card mutual exclusion.
- **Real-Time Audio Engine, 32 MB Slot-0 Safety & Portable INI**:
  - Dedicated `CALLBACK_EVENT` high-priority audio thread + lock-free SPSC ring buffer; sleep/backlight wake lock (`SystemIdleTimerReset` + dynamic `BKL1:` `D0`).
  - `stb_image` / `stb_image_write` routed through [large_alloc](src/platform/large_alloc.cpp) (`>= 2 MB` allocated via `VirtualAlloc` into WinCE's `0x42000000+` shared region and freed immediately after scaling); built-in QSL test card, 8×8 bitmap callsign overlay, PNG auto-save to `<exe_dir>\SavedSSTV\`, and portable `<exe_dir>\wmsstv.ini`.
- **High-DPI Portrait, Landscape (`480×272`), Pure CE5 UI & Extensible i18n**:
  - Live `800–2600 Hz` FFT waterfall with `1200/1500/1900/2300 Hz` color markers & Peak/CLIP meter; automatic side-by-side landscape layout (`60%` canvas + right control pane); graceful pure CE5 `CommandBar` fallback when `aygshell.dll` is absent.
  - Built-in **English (`en-US`)** and **Simplified Chinese (`zh-CN`)** UTF-8 catalogs embedded as `RCDATA` (zero external files required), with automatic OS `LANGID` detection and live runtime switching via `Tools → Language` (persisted in `wmsstv.ini`). Adding new languages requires no rebuild: copy [en-US.lang](resources/lang/en-US.lang) and drop a UTF-8 `.lang` file into `<exe_dir>\lang\` for automatic discovery and English fallback.
- **Optional SEH-Guarded Hardware DSP Plugin DLLs (`COREDLL.dll`-only)**:
  - `wmsstv_dsp_armv5te.dll` (`7.5 KB`, VS2008 `armasm.exe` `SMULBB`/`SMLABB`/`SMULWB`/`QADD`)
  - `wmsstv_dsp_vfpv2.dll` (`12 KB`, VS2008 KB947894 `/QRfpe-`, strict `d0-d15`)
  - `wmsstv_dsp_armv7.dll` (`12.5 KB`, CeGCC ARMv7 `SMLAD` dual-16-bit SIMD + branchless `CLZ` CORDIC + `RBIT` FFT, zero external imports, runs on WM6.1/6.5 without `LoadModuleLow`)
  - Built-in `Tools → DSP Acceleration...` switcher & live A/B benchmark dialog; unsupported hardware cleanly caught via Win32 SEH with zero crashes.

---

## Platform Compatibility Matrix

| Platform | Binary / Subsystem | Shell Strategy | Recommended DSP |
| :--- | :--- | :--- | :--- |
| **Windows Mobile 6.0 / 6.1 / 6.5 (Pro / Standard)** | Unified `ARMV4I` (`/SUBSYSTEM:WINDOWSCE,5.00`) | Dynamic `aygshell.dll` + `HI_RES_AWARE` | `Auto` (ARMv7 / VFPv2 / ARMv5TE / Fixed Q15) |
| **Windows Mobile 5.0 (Pocket PC & Standard Smartphone)** | Same `ARMV4I` EXE | Dynamic `aygshell.dll` + 131 DPI 2-row keypad UI + built-in file picker | `Auto` (ARMv5TE / Fixed Q15) |
| **Windows CE 5.0** (e.g. `480×272` PNA) | Same `ARMV4I` EXE | Standard `CommandBar` fallback | `Auto` (ARMv5TE / Fixed Q15) |
| **Win32 Desktop (`x86`)** | `x86` (`/MT`) | Native Win32 window | `Auto` (`wmsstv_dsp_x86_fp.dll` / Fixed Q15) |

---

## Radio Interfacing Quick Start

1. **Acoustic Coupling**: Place the handheld near the transceiver speaker/mic; use `SSTV → Load Test Card` and `Callsign & Overlay...` to test TX immediately.
2. **Audio Cable + VOX**: Connect isolated line audio and enable transceiver VOX; keep input level below the red `CLIP` indicator on the waterfall meter.
3. **Serial / Bluetooth COM PTT**: Configure COM port and RTS/DTR keying in `Tools → Setup → TRX Control` (shared by SSTV and Digi modes).
4. **Offline WAV Decode**: Use `SSTV → Decode WAV File...` to decode 16-bit mono PCM recordings and save PNGs.

---

## Building, Testing & Packaging

Requires **Visual Studio 2008 (`VC++ 9.0`)**, **Windows Mobile 6 Professional SDK**, and optionally WSL2 CeGCC (`/opt/cegcc/bin/arm-mingw32ce-gcc`).

```powershell
# 1. Build Win32 (x86) + plugin & run full dual-backend 10+20 regression + INI/memory tests
.\scripts\build_x86.ps1 -Configuration Release -Action Build

# 2. Build WM6 ARMV4I EXE + arm_bench + ARMv5TE/VFPv2 plugins & run dumpbin PE compliance gate
.\scripts\build_wm_arm.ps1 -Configuration Release -Action Build

# 3. (Optional, WSL2) Build CeGCC ARMv7 VFPv3-D16 plugin
wsl -e sh scripts/build_plugins_cegcc.sh

# 4. Package Microsoft .CAB installer, portable .ZIPs & SHA256SUMS.txt into build\release\
.\scripts\build_release.ps1 -Version v1.0.0

# 5. Automated WM6 Emulator / Device verification (RAPI 1):
.\scripts\run_arm_bench.ps1     # Device benchmark + 3-plugin SEH guard check
.\scripts\run_wm_smoke.ps1      # WMSSTV.exe end-to-end WAV decode & TX card smoke
.\scripts\run_wm_gui_gate.ps1   # Portrait, 480x272 Landscape & pure CE5 screenshot gate
.\scripts\test_cab_wm.ps1       # wceload.exe CAB install & installed-path smoke
```

---

## Documentation & License

In addition to source code, `WMSSTV` maintains reusable engineering guides for Windows Mobile / WinCE native C/C++ development, multi-ISA plugins, and RAPI automation:

- **Docs Index**: [docs/README.md](docs/README.md)
- **Architecture & Threading**: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- **WM6 Pro / WM5 Standard / Pure CE5 Platform Guide**: [docs/WM_CE_PLATFORM_GUIDE.md](docs/WM_CE_PLATFORM_GUIDE.md)
- **Real-Time Audio, Fixed-Point SSTV & Multi-ISA Plugin ABI**: [docs/DSP_AND_PLUGINS.md](docs/DSP_AND_PLUGINS.md)
- **Building & CAB Packaging**: [docs/BUILDING.md](docs/BUILDING.md)
- **Testing & RAPI 1 Device Gates**: [docs/TESTING.md](docs/TESTING.md)
- **First Real Hardware Report (Unitech PA692 / TI AM3715 ARMv7 / WM6.5 + Screenshots)**: [docs/FIRST_HARDWARE_TEST_AM3715.md](docs/FIRST_HARDWARE_TEST_AM3715.md)
- **ARMv6Z Real Hardware Report (Huawei EC T820 / Samsung S3C6410 ARM1176 + VFP11 / WM6.1 + Screenshots)**: [docs/HARDWARE_TEST_S3C6410.md](docs/HARDWARE_TEST_S3C6410.md)
- **ARMv6 No-VFP Real Hardware Report (Opticon H-21 / Qualcomm MSM7225 / English WM6.5 VGA + 3-Device Matrix)**: [docs/HARDWARE_TEST_OPTICON_H21.md](docs/HARDWARE_TEST_OPTICON_H21.md)
- **ARMv5TEJ Real Hardware Report (Huawei C8300 / HiSilicon K3 Hi3611 / WM6.5.3 HVGA + 4-Device Matrix)**: [docs/HARDWARE_TEST_HUAWEI_C8300.md](docs/HARDWARE_TEST_HUAWEI_C8300.md)
- **Troubleshooting**: [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md)
- **Localization / i18n Extension Guide**: [docs/I18N_GUIDE.md](docs/I18N_GUIDE.md)
- **Engineering Contract & Audits**: [AGENTS.md](AGENTS.md) | [docs/pocketdigi_audit.md](docs/pocketdigi_audit.md) | [docs/toolchain_detected.md](docs/toolchain_detected.md) | [docs/RELEASE_NOTES_v1.0.md](docs/RELEASE_NOTES_v1.0.md)
- Licensed under **GNU GPLv2** (see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)). Credits: Vojtech Bubnik (OK1IAK), Tomi Manninen (OH2BNS), Jonathan Dawson (PicoSSTV), and Sean Barrett (`stb`).
