# WMSSTV Agent & Engineering Guidelines

This file is the authoritative engineering contract for `WMSSTV` (GPLv2). Every contributor and AI agent working in this repository must follow these rules strictly.

## 1. Project Scope & Licensing
- **Project**: `WMSSTV` — retro Windows Mobile / Windows CE all-mode amateur digital radio & SSTV transceiver software.
- **License**: **GPLv2** (inherited from PocketDigi 1.0.12; see `LICENSE` and `THIRD_PARTY_NOTICES.md`). Never strip upstream copyright headers when adapting files from `upstream/pocketdigi-1.0.12/`.
- **Modes**: Retain all legacy PocketDigi digital modes (PSK31/63/125, RTTY, CW, MFSK16/8, Olivia/Contestia/RTTYM, Feld-Hell, Throb/ThrobX, AX.25) and extend with **SSTV** RX/TX in Milestone 2+.
- **Target Platforms**:
  1. **Windows Mobile 6.x Professional** (primary target, `ARMV4I`)
  2. **Windows Mobile 5.0** (downward binary compatible)
  3. **Windows CE 5.0** (downward binary compatible, graceful Shell degradation)
  4. **Win32 (x86)** desktop build for rapid development, UI debugging, and automated test harnesses (`sstv_bench.exe`).

## 2. Compiler & Language Red Lines (VC++ 9.0 / VS2008)
- **Authoritative compiler**: Visual Studio 2008 (`VC++ 9.0`, `cl.exe 15.00`). Never rely on a modern compiler to prove VS2008 compatibility.
- **Language standard**:
  - C++ files: strict **C++98/03** only. **Forbidden**: `auto` type deduction, `nullptr`, range-based `for`, lambdas, `enum class`, `override`/`final`, `<cstdint>`, `<thread>`, `<atomic>`, `<array>`, `<chrono>`, designated initializers.
  - C files: strict **C89** only (declarations at top of blocks, no `//` where C89 strictness matters, no C99 VLAs or designated initializers).
- **Fixed-width integers**: Always include `src/common/compat_types.h` (`int8_t`, `uint8_t`, `int16_t`, `uint16_t`, `int32_t`, `uint32_t`, `int64_t`, `uint64_t`, `uintptr_t`, `intptr_t`).
- **Static CRT**: Always compile with `/MT` (Release) and `/MTd` (Debug). Never produce binaries importing `MSVCR90.dll`, `MSVCR90D.dll`, `MSVCP90.dll`, or `MFC90U.dll`.

## 3. WM5 / WM6 / CE5 Unified Binary Compatibility Red Lines
- **Subsystem version**: ARM Smart Device builds use the **Windows Mobile 6 Professional SDK (`ARMV4I`)**, but the linker **MUST** explicitly pass **`/SUBSYSTEM:WINDOWSCE,5.00`** (never the default `5.02`) so a single EXE runs on CE 5.0 (`5.00`), WM 5.0 (`5.01`), and WM 6.x (`5.02`).
- **Zero static `aygshell.lib` or `imaging.lib`**:
  - **Forbidden** in linker inputs for any EXE or core DLL.
  - All Windows Mobile Shell / SIP / gesture / menu-bar APIs (`SHCreateMenuBar`, `SHInitDialog`, `SHHandleWMActivate`, `SHHandleWMSettingChange`, `SHSipInfo`, `SHRecognizeGesture`, etc.) must go through `src/platform/wm_shell_compat.{h,cpp}` using `LoadLibrary` + `GetProcAddress` with safe fallback on pure CE 5.0 and Win32.
  - Image decode/encode (Milestone 2+) uses vendored `third_party/stb/` rather than `imaging.lib`.
- **High-DPI awareness**: WinCE resource scripts (`src/ui/wmsstv_ce.rc`) must include `HI_RES_AWARE CEUX {1}` for crisp 1:1 rendering on VGA (480x640) and WVGA (480x800) displays. Query screen dimensions and DPI dynamically (`GetSystemMetrics`, `GetDeviceCaps`); never hardcode 96 DPI or 240x320 geometry in new UI code.
- **No current working directory on WinCE**: WinCE has no CWD concept. Always construct absolute paths from `GetModuleFileName` or `SHGetSpecialFolderPath` (`coredll.dll`).

## 4. 32 MB Virtual Memory, 64 KiB Stack & Real-Time Audio Red Lines
- **32 MB Slot-0 virtual address limit**: On WinCE 5.x / WM5 / WM6, all threads and heaps of a process share one 32 MB virtual address slot.
  - Any single allocation **`>= 2 MB`** (e.g., high-resolution SSTV TX source image buffers) **MUST** go through `src/platform/large_alloc.{h,cpp}`, which uses `VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS)` + `MEM_COMMIT` on WinCE (landing in the `0x42000000+` shared large memory area above Slot 0).
- **64 KiB ARMV4I thread stack limit** (lesson from WM6 field debugging):
  - Never place large arrays or structs (e.g., `> 4 KiB` buffers, `Trx` structs, FFT scratch arrays) on the stack, especially in recursive functions or functions compiled with `/O2` where inlining can combine frames and skip past the stack guard page. Allocate large working buffers on the heap or `large_alloc`.
- **Real-time audio architecture** (Milestone 2 target):
  - Use `coredll.dll` `waveIn` / `waveOut` with `CALLBACK_EVENT` on a dedicated high-priority audio thread + lock-free SPSC ring buffers, completely decoupled from the UI message loop.
  - Enforce strict half-duplex mutual exclusion (fully close RX before opening TX and vice versa) for WM audio driver stability.

## 5. Multi-ISA & Optional Hardware Acceleration Plugin Red Lines
- **Baseline executable**: Main EXE ships pure fixed-point `ARMV4I` DSP kernels that run on every target device.
- **Optional acceleration plugins**: Future ARMv5TE/WMMX, VFPv2, or experimental ARMv7 kernels must be built as standalone DLLs loaded dynamically via pure `extern "C"` function tables defined in `src/dsp_hal/dsp_abi.h`.
- **ABI & toolchain isolation**:
  - **Never** statically link `.lib` and `.a` files across MSVC and CeGCC.
  - Any future CeGCC-built DLL **MUST** pass `-mfloat-abi=softfp` and restrict VFP register usage to VFPv2 (`d0-d15`) on WM6.
  - Runtime hardware capability probing (`src/dsp_hal/cpu_probe.{h,cpp}`) must verify ISA support using `IsProcessorFeaturePresent` combined with Win32 SEH (`__try` / `__except(EXCEPTION_ILLEGAL_INSTRUCTION)`) before activating accelerated kernels.
  - **Microsoft KB947894**: If hardware VFP codegen is ever enabled in VS2008, `/QRfpe-` must be passed manually on the compiler command line.

## 6. VS2008 Project & Build Hygiene
- **Formal build entrypoints**:
  - `scripts/build_x86.ps1` — builds `Win32` (`WMSSTV` + `sstv_bench`) via VS2008 and runs `sstv_bench.exe`.
  - `scripts/build_wm_arm.ps1` — builds `Windows Mobile 6 Professional SDK (ARMV4I)` (`WMSSTV`) via VS2008 and runs `dumpbin /headers` + `dumpbin /imports` compliance verification.
- **VS2008 file formatting**: Keep `.sln` and `.vcproj` files in ASCII/Windows-1252 with **CRLF** line endings. Never run concurrent `devenv.com` invocations against the same solution.
- **Device deployment caution** (WM6 lesson): Remember WM6's close button often performs Smart Minimize and WinCE caches loaded DLLs system-wide. Terminate previous processes cleanly before deploying updated binaries.
- **Git hygiene**: Never commit build outputs (`bin/`, `obj/`, `*.obj`, `*.pdb`, `*.exe`, `*.ncb`, `*.suo`, `*.user`, `*.log`, `tmp/`). Keep `upstream/` untouched as verbatim reference.
