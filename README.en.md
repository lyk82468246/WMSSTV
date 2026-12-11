# WMSSTV — Retro All-Mode Amateur Digital Radio & SSTV Transceiver for Windows Mobile / WinCE

**English** | [简体中文](README.md)

**WMSSTV** is an open-source amateur radio all-mode digital & **SSTV (Slow-Scan Television)** transceiver targeting retro **Windows Mobile 6.x / Windows Mobile 5.0 / Windows CE 5.0 (`ARMV4I`)** handhelds alongside a **Win32 (`x86`)** desktop build for rapid development and automated host testing.

Built upon **PocketDigi 1.0.12** (GPLv2), WMSSTV preserves the complete suite of classic HF digital modes (PSK31/63/125, RTTY, CW, MFSK16/8, Olivia/Contestia/RTTYM, Feld-Hell/FM-Hell, Throb/ThrobX, AX.25, RSID, and live waterfall) under a clean, modular Visual Studio 2008 architecture engineered for the real-world constraints of vintage WinCE devices, paving the way for fixed-point SSTV RX/TX.

---

## Key Engineering Highlights

- **Single Unified `ARMV4I` Binary Across WM6 / WM5 / CE5**:
  - Built with Visual Studio 2008 (`VC++ 9.0`) and the Windows Mobile 6 Professional SDK while explicitly linking with `/SUBSYSTEM:WINDOWSCE,5.00`, allowing one EXE to run on CE 5.0 (`5.00`), WM 5.0 (`5.01`), and WM 6.x (`5.02`).
  - **Static CRT (`/MT`) & Zero MFC**: No runtime dependency on `MSVCR90.dll` or `MFC90U.dll`.
  - **Zero Static `aygshell.lib` / `imaging.lib` Imports**: All PocketPC/WM Shell, SIP, menu-bar, and gesture APIs go through [wm_shell_compat](src/platform/wm_shell_compat.cpp) via `LoadLibrary("aygshell.dll")` + `GetProcAddress` (with WM ABI ordinal fallback), degrading gracefully to standard `CommandBar` menus on pure WinCE 5.0.
  - **Native High-DPI Rendering**: WinCE resources embed `HI_RES_AWARE CEUX { 1 }` for crisp 1:1 rendering on VGA (480×640) and WVGA (480×800) displays.
- **32 MB Slot-0 Virtual Memory & 64 KiB Stack Safety**:
  - Single allocations `>= 2 MB` (such as high-resolution SSTV TX source images) route through [large_alloc](src/platform/large_alloc.cpp), using `VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS)` + `MEM_COMMIT` on WinCE so buffers land in the `0x42000000+` shared large-memory area outside the 32 MB Slot-0 heap.
  - Large working buffers are kept off the 64 KiB ARMV4I thread stack.
- **Pluggable Fixed-Point DSP HAL**:
  - Main executable ships portable fixed-point `ARMV4I` reference kernels ([dsp_abi.h](src/dsp_hal/dsp_abi.h), [cpu_probe.cpp](src/dsp_hal/cpu_probe.cpp)).
  - Prepared for optional dynamically loaded ISA acceleration DLLs (ARMv5TE/WMMX, VFPv2, experimental ARMv7) verified at runtime via `IsProcessorFeaturePresent` + Win32 SEH (`__try` / `__except`).

---

## Current Status & Roadmap

- **Milestone 1 (Complete)**: Upstream PocketDigi 1.0.12 import, licensing & audit, `AGENTS.md` & architecture docs, `compat_types` / `wm_shell_compat` / `large_alloc` / `dsp_hal` foundations, VS2008 dual-platform (`Win32` + `ARMV4I`) 0-error builds, `sstv_bench.exe` self-tests, and automated `dumpbin` PE compliance verification.
- **Legacy Digital Modes Retained**: BPSK31/63/125, QPSK31, PSK63F/125F, RTTY, CW, MFSK16/8, Olivia, Contestia, RTTYM, Feld-Hell/FM-Hell, Throb/ThrobX, AX.25, and RSID.
- **Milestone 2 (Planned)**: Refactor legacy `CALLBACK_WINDOW` audio to a dedicated high-priority `CALLBACK_EVENT` audio thread + lock-free SPSC ring buffers + strict half-duplex mutual exclusion; implement fixed-point SSTV RX/TX (Martin M1/M2, Scottie S1/S2, Robot 36, PD120) with automated WAV loopback regression tests in `sstv_bench.exe`.
- **Milestone 3 (Planned)**: SSTV image viewer/transmitter UI, `stb_image` / `stb_image_write` integration over `large_alloc`, high-DPI/rotation layout polish, and optional hardware-accelerated DSP plugin DLLs.

---

## Building & Verification

### Prerequisites

- **Visual Studio 2008 (VC++ 9.0)** — authoritative compiler (strict C89 / C++98)
- **Windows Mobile 6 Professional SDK** — required for `ARMV4I` Smart Device builds
- Windows PowerShell

### Build Scripts

```powershell
# 1. Build Win32 (x86) WMSSTV + sstv_bench and run host self-tests
.\scripts\build_x86.ps1 -Configuration Release -Action Rebuild

# 2. Build Windows Mobile 6 Professional SDK (ARMV4I) and run dumpbin compliance gate
.\scripts\build_wm_arm.ps1 -Configuration Release -Action Rebuild
```

`build_wm_arm.ps1` automatically verifies `build\out\ARMV4I\<Config>\WMSSTV.exe` using `dumpbin /headers` and `dumpbin /imports`:
- Machine: `1C2 (Thumb)` / ARM
- Subsystem: `Windows CE GUI`, version **`5.00`**
- Imports: `commctrl.dll` and `COREDLL.dll` only (**no** `AYGSHELL.dll`, `IMAGING.dll`, `MSVCR90.dll`, or `MFC90U.dll`)

---

## Repository Layout

```text
WMSSTV/
├── AGENTS.md                   # Engineering red lines & contributor contract
├── LICENSE                     # GNU GPLv2 license
├── THIRD_PARTY_NOTICES.md      # Upstream & third-party attribution
├── build/vs2008/               # Authoritative VS2008 solution & projects
├── docs/                       # Architecture, toolchain report, & PocketDigi audit
├── scripts/                    # Automated build & dumpbin verification scripts
├── src/
│   ├── common/                 # VC9/GCC fixed-width types & macros (compat_types.h)
│   ├── platform/               # Dynamic aygshell shim & >=2 MB VirtualAlloc wrapper
│   ├── dsp_hal/                # Pure C DSP vtable ABI, SEH CPU probe, & Q15 baseline
│   ├── audio/                  # Sound I/O & sample-rate calibration
│   ├── modems/legacy/          # Adapted PocketDigi 1.0.12 modems & fixed-point DSP
│   └── ui/                     # Win32 / WinCE UI, waterfall, & HI_RES_AWARE resources
├── tests/sstv_bench/           # Win32 x86 host self-test & benchmark harness
├── third_party/                # PicoSSTV (MIT) & stb_image / stb_image_write
└── upstream/pocketdigi-1.0.12/ # Verbatim PocketDigi 1.0.12 reference archive
```

---

## Documentation

- [AGENTS.md](AGENTS.md) — Compiler, WM5/WM6/CE5 binary compatibility, memory/stack, and build rules
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — Layered architecture and compatibility strategy
- [docs/pocketdigi_audit.md](docs/pocketdigi_audit.md) — Technical audit of upstream PocketDigi 1.0.12
- [docs/toolchain_detected.md](docs/toolchain_detected.md) — Detected host VS2008 & SDK toolchain inventory

---

## License & Acknowledgments

Licensed under the **GNU General Public License v2.0 (GPLv2)** — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Credits:
- **Vojtech Bubnik (OK1IAK)** — Original author of PocketDigi 1.0.12
- **Tomi Manninen (OH2BNS)** & gMFSK contributors
- **Jonathan Dawson (`dawsonjon`)** — PicoSSTV (MIT) fixed-point SSTV reference
- **Sean Barrett** — `stb_image.h` / `stb_image_write.h` (MIT / Public Domain)
